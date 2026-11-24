#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "lm.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include "common.h"
#include <bcrypt.h>
#include <dxgi1_2.h>
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <deque>
#include <exception>
#include <cwctype>
#include <cstring>
#include <functional>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <sstream>
#include <thread>
#include <vector>
#include "jsonlite.h"
#include "overlay.h"
#include "ui_bridge.h"

namespace cronq::lm {
namespace {
// Immutable upstream revision and SHA-256: partial and corrupted files never become models.
constexpr uint64_t kModelBytes = 986048800;
constexpr char kModelHash[] = "f530705d447660a4336c329981af164b471b60b974b1d808d57e8ec9fe23b239";
constexpr char kModelUrl[] = "https://huggingface.co/bartowski/Qwen2.5-Coder-1.5B-Instruct-GGUF/resolve/1af47f78b1f9b0c242fabe43f7a365d5a67f3207/Qwen2.5-Coder-1.5B-Instruct-Q4_K_M.gguf";
constexpr int kDefaultContext = 4096;
constexpr int kVulkanTestTimeoutMs = 45000;
constexpr size_t kMaxHistory = 4 * 1024 * 1024;
std::mutex g_mutex, g_processMutex;
std::deque<std::string> g_events;
std::thread g_worker, g_hardwareWorker;
std::atomic<bool> g_hardwareBusy{false};
std::atomic<bool> g_busy{false}, g_cancel{false};
std::atomic<bool> g_stopRequested{false}, g_chatActive{false};
HWND g_window = nullptr;
HANDLE g_process = nullptr, g_job = nullptr;
int g_port = 0, g_loadedContext = 0;
std::wstring g_loadedModel, g_benchmarkedModel;
std::string g_loadedVulkan, g_preferredVulkan, g_failedVulkan;
int g_benchmarkedContext = 0;
std::string g_key;
struct VulkanDevice { std::string id, name, kind; };
struct Generation {
    int temperature = 20, topP = 95, replyTokens = 4096; // Sampling values are hundredths.
    std::string thinking = "default";
};
struct State {
    std::string phase = "missing", detail, error, backend, comparison;
    uint64_t downloaded = 0;
    double speed = 0;
    int context = kDefaultContext;
    Generation generation;
    std::string device = "auto", activeDevice;
    std::vector<VulkanDevice> devices;
    std::vector<std::string> graphicsAdapters;
    bool devicesScanned = false;
    bool model = false, running = false;
} g_state;
bool g_initialized = false;
struct InstalledModel { std::wstring path; std::string name, source; };
std::vector<InstalledModel> g_models;
std::wstring g_selected;
bool g_scanned = false;
bool Alive();

std::string Quote(const std::string& s) { return "\"" + json::Escape(s) + "\""; }
std::wstring Directory() {
    auto path = DataDir() + L"\\lm";
    CreateDirectoryW(path.c_str(), nullptr);
    return path;
}
std::wstring SettingsFile() { return Directory() + L"\\settings.ini"; }
std::string ReadSetting(const wchar_t* key, const wchar_t* fallback) {
    wchar_t value[128]{};
    GetPrivateProfileStringW(L"LM", key, fallback, value, ARRAYSIZE(value), SettingsFile().c_str());
    return Narrow(value);
}
bool SaveSetting(const wchar_t* key, const std::string& value) {
    return WritePrivateProfileStringW(L"LM", key, Widen(value).c_str(), SettingsFile().c_str()) != FALSE;
}
bool ParseGeneration(const std::string& values, Generation* out) {
    std::istringstream stream(values);
    std::string temp, topP, tokens, extra;
    Generation generation;
    if (!(stream >> temp >> topP >> tokens >> generation.thinking) || stream >> extra ||
        !json::ParseInt(temp, 0, 200, &generation.temperature) ||
        !json::ParseInt(topP, 1, 100, &generation.topP) ||
        !json::ParseInt(tokens, 1, 32768, &generation.replyTokens) ||
        (generation.thinking != "default" && generation.thinking != "on" && generation.thinking != "off"))
        return false;
    *out = generation;
    return true;
}
std::wstring Model() { return Directory() + L"\\qwen2.5-coder-1.5b-q4_k_m.gguf"; }
std::wstring SelectedModel() { return g_selected.empty() ? Model() : g_selected; }
uint64_t FileSize(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    return GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)
        ? (uint64_t(data.nFileSizeHigh) << 32) | data.nFileSizeLow : 0;
}
struct File {
    HANDLE handle = INVALID_HANDLE_VALUE;
    explicit File(HANDLE h) : handle(h) {}
    ~File() { if (handle && handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
};
void CheckCancel() { if (g_cancel) throw std::runtime_error("Cancelled"); }
void Notify(const std::string& message) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_events.push_back(message);
    }
    PostMessageW(g_window, WM_CRONQ_LM, 0, 0);
}
void Wake() { PostMessageW(g_window, WM_CRONQ_LM, 0, 0); }
void Phase(const std::string& phase, const std::string& detail = {}) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_state.phase = phase;
        g_state.detail = detail;
        g_state.error.clear();
    }
    Wake();
}
void Publish() {
    std::lock_guard<std::mutex> lock(g_mutex);
    const auto& generation = g_state.generation;
    std::string devices = "[";
    for (const auto& device : g_state.devices) {
        if (devices.size() > 1) devices += ",";
        devices += "{\"id\":" + Quote(device.id) + ",\"name\":" + Quote(device.name) +
            ",\"kind\":" + Quote(device.kind) + "}";
    }
    devices += "]";
    std::string adapters = "[";
    for (const auto& name : g_state.graphicsAdapters) {
        if (adapters.size() > 1) adapters += ",";
        adapters += Quote(name);
    }
    adapters += "]";
    ui::PostToUi("{\"type\":\"lm-state\",\"phase\":" + Quote(g_state.phase) +
        ",\"detail\":" + Quote(g_state.detail) + ",\"error\":" + Quote(g_state.error) +
        ",\"backend\":" + Quote(g_state.backend) + ",\"comparison\":" + Quote(g_state.comparison) +
        ",\"downloaded\":" + std::to_string(g_state.downloaded) + ",\"total\":" + std::to_string(kModelBytes) +
        ",\"speed\":" + std::to_string(g_state.speed) + ",\"context\":" + std::to_string(g_state.context) +
        ",\"temperature\":" + std::to_string(generation.temperature) +
        ",\"topP\":" + std::to_string(generation.topP) + ",\"replyTokens\":" + std::to_string(generation.replyTokens) +
        ",\"thinking\":" + Quote(generation.thinking) + ",\"device\":" + Quote(g_state.device) +
        ",\"activeDevice\":" + Quote(g_state.activeDevice) + ",\"devices\":" + devices +
        ",\"graphicsAdapters\":" + adapters + ",\"devicesScanning\":" + (g_hardwareBusy ? "true" : "false") +
        ",\"devicesScanned\":" + (g_state.devicesScanned ? "true" : "false") +
        ",\"model\":" + (g_state.model ? "true" : "false") +
        ",\"selected\":" + Quote(Narrow(SelectedModel())) +
        ",\"defaultModel\":" + (SelectedModel()==Model()?"true":"false") +
        ",\"name\":" + Quote(g_selected.empty() || g_selected==Model() ? "Qwen 2.5 Coder · 1.5B" :
            [&] { for(const auto& model:g_models)if(model.path==g_selected)return model.name;return std::string("Local model"); }()) +
        ",\"qwenDownloaded\":" + (FileSize(Model()) == kModelBytes ? "true" : "false") +
        ",\"running\":" + (g_state.running ? "true" : "false") + ",\"busy\":" + (g_busy ? "true" : "false") + "}");
}
bool IsGguf(const std::wstring& path) {
    File file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    char magic[4]{}; DWORD count = 0;
    return file.handle != INVALID_HANDLE_VALUE && ReadFile(file.handle, magic, 4, &count, nullptr) && count == 4 && memcmp(magic,"GGUF",4)==0;
}
std::wstring Env(const wchar_t* key) {
    DWORD count=GetEnvironmentVariableW(key,nullptr,0);
    if(!count || count>32768)return {};
    std::wstring value(count,L'\0');
    count=GetEnvironmentVariableW(key,value.data(),DWORD(value.size()));
    value.resize(count);return value;
}
std::string ReadSmall(const std::filesystem::path& path) {
    const auto size=FileSize(path.wstring());
    if(!size || size>1048576)return {};
    File file(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr));
    std::string text(size,'\0');DWORD read=0;
    return file.handle!=INVALID_HANDLE_VALUE && ReadFile(file.handle,text.data(),DWORD(size),&read,nullptr) && read==size ? text : std::string();
}
std::wstring SavedModel() {
    auto path = ReadSmall(Directory() + L"\\selected-model.txt");
    if (!path.empty()) return Widen(path);
    wchar_t legacy[32768]{};
    GetPrivateProfileStringW(L"LM", L"Selected", L"", legacy, ARRAYSIZE(legacy),
                             (Directory() + L"\\settings.ini").c_str());
    return legacy;
}
bool SaveModel(const std::wstring& path) {
    const auto target = Directory() + L"\\selected-model.txt";
    const auto temporary = target + L".tmp";
    const auto utf8 = Narrow(path);
    std::ofstream stream(std::filesystem::path(temporary), std::ios::binary | std::ios::trunc);
    stream.write(utf8.data(), utf8.size());
    stream.close();
    return stream && MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}
void ScanModels() {
    // Removable drives can disappear during enumeration. Avoid a system
    // "No disk" prompt on the discovery worker.
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, nullptr);
    Phase("scanning","Looking for installed GGUF models…");
    std::vector<InstalledModel> found;
    auto add=[&](const std::wstring& path,const std::string& name,const std::string& source) {
        if(found.size()>=128 || !IsGguf(path))return;
        std::error_code error;
        auto canonical=std::filesystem::weakly_canonical(path,error).wstring();
        if(error)return;
        for(const auto& model:found)if(_wcsicmp(model.path.c_str(),canonical.c_str())==0)return;
        found.push_back({canonical,name,source});
    };
    add(Model(),"Qwen 2.5 Coder · 1.5B","LM Page");
    const auto saved = SavedModel();
    if(!saved.empty())add(saved,Narrow(std::filesystem::path(saved).stem().wstring()),"Added file");
    const auto home=Env(L"USERPROFILE");
    std::vector<std::pair<std::wstring,std::string>> roots;
    if(!home.empty()) {
        roots.push_back({home+L"\\.ollama\\models","Ollama"});
        roots.push_back({home+L"\\.lmstudio\\models","LM Studio"});
        roots.push_back({home+L"\\.cache\\lm-studio\\models","LM Studio"});
        roots.push_back({home+L"\\.cache\\huggingface\\hub","Hugging Face"});
        roots.push_back({home+L"\\Downloads","Downloads"});
        roots.push_back({home+L"\\Desktop","Desktop"});
        roots.push_back({home+L"\\Documents","Documents"});
        roots.push_back({home+L"\\.system-updater\\models","Local Models"});
    }
    roots.push_back({DataDir()+L"\\models","Local Models"});
    const auto programData = Env(L"ProgramData");
    if (!programData.empty()) {
        roots.push_back({programData + L"\\Ollama\\models", "Ollama"});
    } else {
        roots.push_back({L"C:\\ProgramData\\Ollama\\models", "Ollama"});
    }
    const auto ollama=Env(L"OLLAMA_MODELS"),hf=Env(L"HF_HUB_CACHE"),hfHome=Env(L"HF_HOME");
    if(!ollama.empty())roots.push_back({ollama,"Ollama"});
    if(!hf.empty())roots.push_back({hf,"Hugging Face"});
    if(!hfHome.empty())roots.push_back({hfHome+L"\\hub","Hugging Face"});
    wchar_t driveBuffer[512]{};
    if (GetLogicalDriveStringsW(512, driveBuffer)) {
        for (const wchar_t* d = driveBuffer; *d; d += wcslen(d) + 1) {
            const UINT driveType = GetDriveTypeW(d);
            if (driveType == DRIVE_REMOVABLE) {
                roots.push_back({d, "USB Drive"});
            } else if (driveType == DRIVE_FIXED) {
                std::wstring drivePath(d);
                if (!drivePath.empty() && drivePath.back() == L'\\') drivePath.pop_back();
                std::error_code ec;
                if (std::filesystem::is_directory(drivePath + L"\\models", ec)) {
                    roots.push_back({drivePath + L"\\models", "Local Models"});
                }
                ec.clear();
                if (std::filesystem::is_directory(drivePath + L"\\gguf", ec)) {
                    roots.push_back({drivePath + L"\\gguf", "Local Models"});
                }
            }
        }
    }
    for(const auto& root:roots) {
        const std::filesystem::path base(root.first);
        std::error_code error;
        auto iterator=std::filesystem::recursive_directory_iterator(base,std::filesystem::directory_options::skip_permission_denied,error);
        unsigned visited=0;
        const int maxDepth = (root.second == "USB Drive" || root.second == "Downloads" || root.second == "Local Models") ? 2 : 7;
        while(!error && iterator!=std::filesystem::recursive_directory_iterator() && visited++<20000 && found.size()<128) {
            CheckCancel();
            const auto entry=*iterator;
            if(iterator.depth()>maxDepth)iterator.disable_recursion_pending();
            const auto path=entry.path();
            if(entry.is_regular_file(error)) {
                auto extension=path.extension().wstring();
                std::transform(extension.begin(),extension.end(),extension.begin(),[](wchar_t c){return std::towlower(c);});
                if(extension==L".gguf" && path.filename().wstring().find(L"mmproj")==std::wstring::npos)
                    add(path.wstring(),Narrow(path.stem().wstring()),root.second);
                // Ollama stores GGUF weights in digest-named blobs, referenced by manifests.
                if(root.second=="Ollama" && path.wstring().find(L"manifests")!=std::wstring::npos) {
                    std::map<std::string,std::string> manifest;
                    std::vector<std::string> layers;
                    if(json::ParseObject(ReadSmall(path),&manifest) && json::ParseArray(manifest["layers"],&layers)) {
                        for(const auto& layer:layers) {
                            std::map<std::string,std::string> value;
                            if(!json::ParseFlat(layer,&value) || value["mediaType"]!="application/vnd.ollama.image.model")continue;
                            auto digest=value["digest"];
                            if(digest.size()!=71 || digest.rfind("sha256:",0)!=0 || digest.find_first_not_of("0123456789abcdef",7)!=std::string::npos)continue;
                            digest[6]='-';
                            add((base/L"blobs"/Widen(digest)).wstring(),Narrow(path.parent_path().filename().wstring())+":"+Narrow(path.filename().wstring()),"Ollama");
                        }
                    }
                }
            }
            error.clear();iterator.increment(error);
        }
    }
    std::string list="[";
    for(const auto& model:found) {
        if(list.size()>1)list+=",";
        list+="{\"path\":"+Quote(Narrow(model.path))+",\"name\":"+Quote(model.name)+",\"source\":"+Quote(model.source)+"}";
    }
    list+="]";
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_models=std::move(found);g_scanned=true;
        if(g_selected.empty() && !saved.empty())g_selected=saved;
        if(!g_selected.empty() && !IsGguf(g_selected))g_selected.clear();
        // Prefer an existing model if our default has not been downloaded yet.
        if(g_selected.empty() && FileSize(Model())!=kModelBytes && !g_models.empty())g_selected=g_models.front().path;
        g_state.model=IsGguf(SelectedModel());
    }
    Notify("{\"type\":\"lm-models\",\"models\":"+list+"}");
    Phase(Alive()?"ready":IsGguf(SelectedModel())?"downloaded":"missing","Installed model scan complete.");
}
struct Internet {
    HINTERNET handle;
    explicit Internet(HINTERNET h) : handle(h) {}
    ~Internet() { if (handle) WinHttpCloseHandle(handle); }
};
std::string Header(HINTERNET h, DWORD kind) {
    DWORD bytes = 0;
    WinHttpQueryHeaders(h, kind, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &bytes, WINHTTP_NO_HEADER_INDEX);
    if (!bytes || bytes > 32768) return {};
    std::vector<wchar_t> buffer(bytes / sizeof(wchar_t) + 1);
    if (!WinHttpQueryHeaders(h, kind, WINHTTP_HEADER_NAME_BY_INDEX, buffer.data(), &bytes, WINHTTP_NO_HEADER_INDEX)) return {};
    return Narrow(buffer.data());
}
// Synchronous WinHTTP handles stay on their owner thread. Cancellation is
// checked between reads; stop/exit terminates the local job to unblock its socket.
void Http(const std::string& url, const std::string& body, const std::wstring& extra,
          const std::function<void(DWORD, HINTERNET)>& headers,
          const std::function<void(const char*, size_t)>& chunk, int receiveMs = 300000) {
    CheckCancel();
    const auto wide = Widen(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = DWORD(-1);
    if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts)) throw std::runtime_error("Invalid service address.");
    const bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    if (!secure && host != L"127.0.0.1") throw std::runtime_error("An insecure remote download was blocked.");
    const std::wstring path = std::wstring(parts.lpszUrlPath, parts.dwUrlPathLength) +
        std::wstring(parts.lpszExtraInfo ? parts.lpszExtraInfo : L"", parts.dwExtraInfoLength);
    Internet session(WinHttpOpen(L"System Updater-LM/1", secure ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY : WINHTTP_ACCESS_TYPE_NO_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.handle) throw std::runtime_error("Could not open a network session.");
    WinHttpSetTimeouts(session.handle, 10000, 10000, 30000, secure ? 30000 : receiveMs);
    Internet connection(WinHttpConnect(session.handle, host.c_str(), parts.nPort, 0));
    if (!connection.handle) throw std::runtime_error("Could not connect. Check your internet connection.");
    Internet request(WinHttpOpenRequest(connection.handle, body.empty() ? L"GET" : L"POST", path.c_str(),
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0));
    if (!request.handle) throw std::runtime_error("Could not create the network request.");
    DWORD policy = WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(request.handle, WINHTTP_OPTION_REDIRECT_POLICY, &policy, sizeof(policy));
    if (!secure) {
        // A streamed completion owns its connection. Do not put it back into
        // WinHTTP's global pool for the next template or tokenization request.
        DWORD disabled = WINHTTP_DISABLE_KEEP_ALIVE | WINHTTP_DISABLE_REDIRECTS;
        if (!WinHttpSetOption(request.handle, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof(disabled)))
            throw std::runtime_error("Could not configure the local model connection.");
    }
    std::wstring all = L"Accept: */*\r\nContent-Type: application/json\r\n" + extra;
    if (!secure) all += L"Authorization: Bearer " + Widen(g_key) + L"\r\n";
    CheckCancel();
    const auto connectionError = [&](const char* operation) {
        const auto error = GetLastError();
        CheckCancel();
        if (secure) throw std::runtime_error("Download connection interrupted. Retry to resume.");
        throw std::runtime_error(std::string(operation) + " failed for the local engine (Windows error " +
                                 std::to_string(error) + ").");
    };
    if (!WinHttpSendRequest(request.handle, all.c_str(), DWORD(-1), nullptr, 0, DWORD(body.size()), 0))
        connectionError("Sending the request");
    for (size_t offset = 0; offset < body.size();) {
        CheckCancel();
        const auto length = DWORD((std::min)(size_t(16384), body.size() - offset));
        DWORD written = 0;
        if (!WinHttpWriteData(request.handle, body.data() + offset, length, &written) || !written)
            connectionError("Sending the prompt");
        offset += written;
    }
    if (!WinHttpReceiveResponse(request.handle, nullptr)) connectionError("Reading the response");
    DWORD code = 0, bytes = sizeof(code);
    if (!WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &code, &bytes, WINHTTP_NO_HEADER_INDEX))
        throw std::runtime_error("Could not read the server response.");
    headers(code, request.handle);
    char buffer[65536];
    for (;;) {
        CheckCancel();
        // Stream the bytes that are ready. Asking for the whole 64 KB
        // synchronously can hold short SSE chunks until the reply finishes.
        DWORD available = sizeof(buffer);
        if (!secure && !WinHttpQueryDataAvailable(request.handle, &available)) {
            CheckCancel();
            throw std::runtime_error("The local engine disconnected.");
        }
        if (!available) break;
        DWORD count = 0;
        if (!WinHttpReadData(request.handle, buffer, (std::min)(available, DWORD(sizeof(buffer))), &count)) {
            CheckCancel();
            throw std::runtime_error("The connection ended unexpectedly. Retry to continue.");
        }
        if (!count) break;
        chunk(buffer, count);
    }
}
std::string Local(const std::string& route, const std::string& body = {}, int receiveMs = 300000) {
    std::string result;
    DWORD status = 0;
    Http("http://127.0.0.1:" + std::to_string(g_port) + route, body, L"",
        [&](DWORD code, HINTERNET) { status = code; },
        [&](const char* data, size_t n) {
            if (result.size() + n > 16 * 1024 * 1024) throw std::runtime_error("The local response is too large.");
            result.append(data, n);
        }, receiveMs);
    if (status != 200) {
        std::map<std::string,std::string> value, error;
        std::string detail;
        if(json::ParseObject(result,&value)) {
            if(json::ParseObject(value["error"],&error))detail=error["message"];
            else detail=value["message"];
        }
        throw std::runtime_error("The local model returned HTTP " + std::to_string(status) +
            (detail.empty()?". Retry or restart the model.":": "+detail.substr(0,500)));
    }
    return result;
}
std::string HashFile(const std::wstring& path) {
    File file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (file.handle == INVALID_HANDLE_VALUE) throw std::runtime_error("Could not read the model file.");
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) throw std::runtime_error("Could not verify the download.");
    if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) != 0) {
        BCryptCloseAlgorithmProvider(alg, 0); throw std::runtime_error("Could not verify the download.");
    }
    std::string result;
    try {
        std::vector<unsigned char> buffer(1024 * 1024);
        for (;;) {
            CheckCancel();
            DWORD count = 0;
            if (!ReadFile(file.handle, buffer.data(), DWORD(buffer.size()), &count, nullptr)) throw std::runtime_error("Could not read the downloaded file.");
            if (!count) break;
            if (BCryptHashData(hash, buffer.data(), count, 0) != 0) throw std::runtime_error("Could not verify the download.");
        }
        unsigned char digest[32];
        if (BCryptFinishHash(hash, digest, sizeof(digest), 0) != 0) throw std::runtime_error("Could not finish download verification.");
        constexpr char hex[] = "0123456789abcdef";
        for (unsigned char b : digest) { result += hex[b >> 4]; result += hex[b & 15]; }
    } catch (...) { BCryptDestroyHash(hash); BCryptCloseAlgorithmProvider(alg, 0); throw; }
    BCryptDestroyHash(hash); BCryptCloseAlgorithmProvider(alg, 0);
    return result;
}
void Verify(const std::wstring& path) {
    Phase("verifying", "Checking the downloaded model…");
    if (FileSize(path) != kModelBytes || HashFile(path) != kModelHash) {
        DeleteFileW(path.c_str());
        throw std::runtime_error("The model did not pass verification. Retry to download a clean copy.");
    }
}
void Download() {
    if (FileSize(Model()) == kModelBytes) {
        Verify(Model());
    } else {
        const auto partial = Model() + L".part";
        uint64_t offset = FileSize(partial);
        if (offset > kModelBytes) { DeleteFileW(partial.c_str()); offset = 0; }
        ULARGE_INTEGER free{};
        if (!GetDiskFreeSpaceExW(Directory().c_str(), &free, nullptr, nullptr) || free.QuadPart < kModelBytes - offset + 64 * 1024 * 1024)
            throw std::runtime_error("Not enough free disk space. Make room for the model (about 1 GB), then retry.");
        File file(CreateFileW(partial.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (file.handle == INVALID_HANDLE_VALUE) throw std::runtime_error("Could not save the model in your app data folder.");
        LARGE_INTEGER position{}; position.QuadPart = offset;
        if (!SetFilePointerEx(file.handle, position, nullptr, FILE_BEGIN)) throw std::runtime_error("Could not resume the download.");
        uint64_t received = offset, base = offset, started = GetTickCount64(), last = 0;
        Phase("downloading", "Downloading Qwen 2.5 Coder 1.5B");
        if (offset < kModelBytes) Http(kModelUrl, "", offset ? L"Range: bytes=" + std::to_wstring(offset) + L"-\r\n" : L"",
            [&](DWORD code, HINTERNET request) {
                if (code != 200 && code != 206) throw std::runtime_error("Model download failed (HTTP " + std::to_string(code) + "). Retry when the service is available.");
                if (code == 206) {
                    const auto range = Header(request, WINHTTP_QUERY_CONTENT_RANGE);
                    if (range.find("bytes " + std::to_string(offset) + "-") != 0 ||
                        range.substr(range.find_last_of('/') + 1) != std::to_string(kModelBytes))
                        throw std::runtime_error("The download server returned an invalid resume range. Retry.");
                } else if (offset) {
                    LARGE_INTEGER zero{};
                    if (!SetFilePointerEx(file.handle, zero, nullptr, FILE_BEGIN) || !SetEndOfFile(file.handle))
                        throw std::runtime_error("Could not restart the model download.");
                    received = base = 0;
                }
            }, [&](const char* data, size_t n) {
                if (received + n > kModelBytes) throw std::runtime_error("The model download has an unexpected size.");
                DWORD written = 0;
                if (!WriteFile(file.handle, data, DWORD(n), &written, nullptr) || written != n)
                    throw std::runtime_error("Could not write the model. Check free disk space and folder permissions.");
                received += n;
                const auto now = GetTickCount64();
                if (now - last >= 250 || received == kModelBytes) {
                    {
                        std::lock_guard<std::mutex> lock(g_mutex);
                        g_state.downloaded = received;
                        g_state.speed = now > started + 500 ? double(received - base) * 1000 / double(now - started) : 0;
                    }
                    Wake(); last = now;
                }
            });
        if (!FlushFileBuffers(file.handle)) throw std::runtime_error("Could not finish saving the model.");
        CloseHandle(file.handle); file.handle = INVALID_HANDLE_VALUE;
        Verify(partial);
        if (!MoveFileExW(partial.c_str(), Model().c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Could not finish installing the model. Retry.");
    }
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_state.model = true;
        g_state.downloaded = kModelBytes;
        g_state.speed = 0;
    }
}
void InterruptServer() {
    std::lock_guard<std::mutex> lock(g_processMutex);
    if (g_job) TerminateJobObject(g_job, 0);
}
void StopServer() {
    std::lock_guard<std::mutex> processLock(g_processMutex);
    if (g_job) { CloseHandle(g_job); g_job = nullptr; }
    if (g_process) {
        if (WaitForSingleObject(g_process, 5000) == WAIT_TIMEOUT) TerminateProcess(g_process, 0);
        CloseHandle(g_process); g_process = nullptr;
    }
    g_port = g_loadedContext = 0;
    g_loadedModel.clear();
    g_loadedVulkan.clear();
    std::lock_guard<std::mutex> lock(g_mutex);
    g_state.running = false;
    g_state.activeDevice.clear();
}
std::wstring Runtime(bool vulkan = false) {
    wchar_t exe[32768]{};
    DWORD count = GetModuleFileNameW(nullptr, exe, 32768);
    if (!count || count >= 32768) throw std::runtime_error("Could not find the bundled model engine.");
    std::wstring root(exe, count);
    root = root.substr(0, root.find_last_of(L"\\/"));
    // The engine matches the overlay's architecture. The x64 distribution also
    // runs under Windows 11's x64 emulation on ARM PCs.
    return root + (vulkan ? L"\\lm-runtime\\vulkan\\llama-server.exe" : L"\\lm-runtime\\llama-server.exe");
}
std::vector<VulkanDevice> ProbeVulkan() {
    const auto runtime = Runtime(true);
    if (GetFileAttributesW(runtime.c_str()) == INVALID_FILE_ATTRIBUTES) return {};

    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    HANDLE reader = nullptr, writer = nullptr;
    if (!CreatePipe(&reader, &writer, &inherit, 0)) return {};
    File output(reader), childOutput(writer);
    if (!SetHandleInformation(reader, HANDLE_FLAG_INHERIT, 0)) return {};
    File input(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
        &inherit, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (input.handle == INVALID_HANDLE_VALUE) return {};
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = input.handle;
    startup.hStdOutput = startup.hStdError = writer;
    PROCESS_INFORMATION process{};
    auto command = L"\"" + runtime + L"\" --verbose --list-devices";
    const auto working = runtime.substr(0, runtime.find_last_of(L"\\"));
    if (!CreateProcessW(runtime.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
            nullptr, working.c_str(), &startup, &process)) return {};
    File child(process.hProcess), thread(process.hThread);
    std::string log;
    for (const auto deadline = GetTickCount64() + 10000; GetTickCount64() < deadline;) {
        char buffer[4096]; DWORD available = 0, read = 0;
        if (PeekNamedPipe(reader, nullptr, 0, nullptr, &available, nullptr) && available) {
            if (!ReadFile(reader, buffer, (std::min)(available, DWORD(sizeof(buffer))), &read, nullptr)) break;
            if (log.size() + read > 65536) break;
            log.append(buffer, read);
        } else if (WaitForSingleObject(child.handle, 25) == WAIT_OBJECT_0 &&
                   (!PeekNamedPipe(reader, nullptr, 0, nullptr, &available, nullptr) || !available)) {
            break;
        }
    }
    if (WaitForSingleObject(child.handle, 0) == WAIT_TIMEOUT) TerminateProcess(child.handle, 1);
    const auto heading = log.find("Available devices:");
    const auto lastLine = log.rfind('\n');
    std::vector<VulkanDevice> devices;
    if (heading == std::string::npos || lastLine == std::string::npos || lastLine <= heading) return devices;
    // The bundled Vulkan backend uses the same device indices in its diagnostics and CLI.
    std::map<std::string, std::string> kinds;
    std::istringstream diagnostics(log.substr(0, heading));
    const std::string prefix = "ggml_vulkan: ";
    for (std::string line; std::getline(diagnostics, line);) {
        const auto marker = line.find(prefix);
        if (marker == std::string::npos) continue;
        const auto start = marker + prefix.size();
        const auto end = line.find(" = ", start);
        if (end == std::string::npos || end == start || line.find_first_not_of("0123456789", start) != end)
            continue;
        const auto id = "Vulkan" + line.substr(start, end - start);
        if (line.find(" | uma: 1 |", end) != std::string::npos) kinds[id] = "integrated";
        if (line.find(" | uma: 0 |", end) != std::string::npos) kinds[id] = "dedicated";
    }
    std::istringstream lines(log.substr(heading, lastLine - heading));
    for (std::string line; std::getline(lines, line);) {
        line = Trim(line);
        if (line.compare(0, 6, "Vulkan") != 0) continue;
        const auto colon = line.find(':');
        if (colon == std::string::npos || colon <= 6 ||
            line.find_first_not_of("0123456789", 6) != colon) continue;
        auto name = Trim(line.substr(colon + 1));
        const auto memory = name.rfind(" (");
        if (memory != std::string::npos) name.resize(memory);
        const auto id = line.substr(0, colon);
        devices.push_back({id, name, kinds[id]});
    }
    return devices;
}
std::vector<std::string> GraphicsAdapterNames() {
    IDXGIFactory1* factory = nullptr;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return {};
    std::vector<std::string> names;
    for (UINT index = 0;; ++index) {
        IDXGIAdapter1* adapter = nullptr;
        if (FAILED(factory->EnumAdapters1(index, &adapter))) break;
        DXGI_ADAPTER_DESC1 desc{};
        if (SUCCEEDED(adapter->GetDesc1(&desc)) && !(desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
            names.push_back(Narrow(desc.Description));
        adapter->Release();
    }
    factory->Release();
    return names;
}
bool IsNativeX64() {
    USHORT process = 0, native = 0;
    using ArchitectureQuery = BOOL (WINAPI*)(HANDLE, USHORT*, USHORT*);
    const auto query = reinterpret_cast<ArchitectureQuery>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2"));
    if (query && query(GetCurrentProcess(), &process, &native))
        return native == IMAGE_FILE_MACHINE_AMD64 && process == IMAGE_FILE_MACHINE_UNKNOWN;
    SYSTEM_INFO system{};
    GetNativeSystemInfo(&system);
    return system.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64;
}
std::string HardwareSnapshot() {
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    GlobalMemoryStatusEx(&memory);
    SYSTEM_INFO system{};
    GetNativeSystemInfo(&system);
    const bool emulated = !IsNativeX64();
    wchar_t cpu[256]{};
    DWORD length = sizeof(cpu);
    RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
        L"ProcessorNameString", RRF_RT_REG_SZ, nullptr, cpu, &length);
    ULARGE_INTEGER disk{};
    GetDiskFreeSpaceExW(DataDir().c_str(), &disk, nullptr, nullptr);
    auto devices = emulated ? std::vector<VulkanDevice>{} : ProbeVulkan();
    auto adapters = GraphicsAdapterNames();
    const auto gpu = devices.empty() ? (adapters.empty() ? std::string{} : adapters.front()) : devices.front().name;
    const bool vulkan = !devices.empty();
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_state.devices = std::move(devices);
        g_state.graphicsAdapters = std::move(adapters);
        g_state.devicesScanned = true;
    }
    constexpr uint64_t mib = 1024 * 1024;
    return "{\"type\":\"hardware-result\",\"ram\":" + std::to_string(memory.ullTotalPhys / mib)
        + ",\"available\":" + std::to_string(memory.ullAvailPhys / mib)
        + ",\"disk\":" + std::to_string(disk.QuadPart / mib)
        + ",\"threads\":" + std::to_string(system.dwNumberOfProcessors)
        + ",\"emulated\":" + (emulated ? "true" : "false")
        + ",\"cpu\":" + Quote(Trim(Narrow(cpu))) + ",\"gpu\":" + Quote(gpu)
        + ",\"vulkan\":" + (vulkan ? "true" : "false") + "}";
}

int FreePort() {
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data)) throw std::runtime_error("Could not start the local model connection.");
    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in address{}; address.sin_family = AF_INET; address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int length = sizeof(address), port = 0;
    if (sock != INVALID_SOCKET && bind(sock, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0 &&
        getsockname(sock, reinterpret_cast<sockaddr*>(&address), &length) == 0) port = ntohs(address.sin_port);
    if (sock != INVALID_SOCKET) closesocket(sock);
    WSACleanup();
    if (!port) throw std::runtime_error("Could not reserve a local model port. Retry.");
    return port;
}
bool Alive() { return g_process && WaitForSingleObject(g_process, 0) == WAIT_TIMEOUT; }
std::wstring EngineLog(bool vulkan) {
    return Directory() + (vulkan ? L"\\engine-vulkan.log" : L"\\engine.log");
}

std::string EngineFailure(const std::wstring& logPath) {
    DWORD code = 0;
    GetExitCodeProcess(g_process, &code);
    char exitCode[16]{};
    std::snprintf(exitCode, sizeof(exitCode), "0x%08lX", static_cast<unsigned long>(code));
    std::string reason = std::string("Engine exited (") + exitCode + ").";
    if (code == 0xC0000135u) reason = "A required engine library is missing. Reinstall System Updater.";
    if (code == 0xC000001Du) reason = "The engine encountered a CPU instruction this PC does not support.";
    const auto log = ReadSmall(logPath);
    size_t end = log.size();
    while (end) {
        const size_t start = log.rfind('\n', end - 1);
        const size_t begin = start == std::string::npos ? 0 : start + 1;
        const auto line = Trim(log.substr(begin, end - begin));
        if (line.find("error") != std::string::npos || line.find("failed") != std::string::npos) {
            reason += " " + line.substr(0, 240);
            break;
        }
        end = start == std::string::npos ? 0 : start;
    }
    return reason + " Details: " + Narrow(logPath);
}
void StartServer(int context, const std::string& vulkan = {}) {
    if (Alive() && g_loadedContext == context && g_loadedModel == SelectedModel() && g_loadedVulkan == vulkan) return;
    StopServer();
    if (!IsGguf(SelectedModel())) throw std::runtime_error("Download or select a supported GGUF model first.");
    const auto runtime = Runtime(!vulkan.empty());
    if (GetFileAttributesW(runtime.c_str()) == INVALID_FILE_ATTRIBUTES)
        throw std::runtime_error("The bundled model engine is missing. Reinstall the complete app; your model download is kept.");
    Phase("starting", vulkan.empty() ? "Loading the model on CPU…" : "Loading the model with Vulkan…");
    unsigned char key[24];
    if (BCryptGenRandom(nullptr, key, sizeof(key), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) throw std::runtime_error("Could not secure the local model connection.");
    g_key.clear();
    constexpr char hex[] = "0123456789abcdef";
    for (auto b : key) { g_key += hex[b >> 4]; g_key += hex[b & 15]; }
    g_port = FreePort();
    std::wstring command = L"\"" + runtime + L"\" -m \"" + SelectedModel() + L"\" --host 127.0.0.1 --port " + std::to_wstring(g_port) +
        L" -c " + std::to_wstring(context) + L" -np 1 " + (vulkan.empty() ? std::wstring(L"-ngl 0 --fit off")
            : L"-ngl auto --fit on --fit-target 1536 -lv 4 -dev " + Widen(vulkan)) + L" --no-webui --no-context-shift --cache-ram 0 --api-key " + Widen(g_key);
    File job(CreateJobObjectW(nullptr, nullptr));
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job.handle || !SetInformationJobObject(job.handle, JobObjectExtendedLimitInformation, &limits, sizeof(limits))) {
        StopServer(); throw std::runtime_error("Could not manage the local model process.");
    }
    SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
    const auto logPath = EngineLog(!vulkan.empty());
    File log(CreateFileW(logPath.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                         &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    File input(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           &inherit, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (log.handle == INVALID_HANDLE_VALUE || input.handle == INVALID_HANDLE_VALUE) {
        StopServer();
        throw std::runtime_error("Could not open the local engine log.");
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = input.handle;
    startup.hStdOutput = startup.hStdError = log.handle;
    PROCESS_INFORMATION process{};
    const auto working = runtime.substr(0, runtime.find_last_of(L"\\"));
    if (!CreateProcessW(runtime.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED,
                        nullptr, working.c_str(), &startup, &process)) {
        const auto error = GetLastError();
        StopServer();
        throw std::runtime_error("Windows could not launch the engine (error " + std::to_string(error) + ").");
    }
    g_process = process.hProcess;
    if (!AssignProcessToJobObject(job.handle, g_process)) {
        TerminateProcess(g_process, 0); CloseHandle(process.hThread); StopServer();
        throw std::runtime_error("Could not manage the local model process.");
    }
    {
        std::lock_guard<std::mutex> lock(g_processMutex);
        g_job = job.handle;
        job.handle = nullptr;
        ResumeThread(process.hThread);
    }
    CloseHandle(process.hThread);
    try {
        const uint64_t deadline = GetTickCount64() + (vulkan.empty() ? 180000 : 75000);
        bool ready = false;
        while (GetTickCount64() < deadline) {
            CheckCancel();
            if (!Alive()) throw std::runtime_error(EngineFailure(logPath));
            try { Local("/health", {}, 2000); ready = true; break; } catch (const std::exception&) { CheckCancel(); }
            Sleep(200);
        }
        if (!ready) throw std::runtime_error("The model did not become ready in time. Details: " + Narrow(logPath));
        if (!vulkan.empty()) {
            const auto logText = ReadSmall(logPath);
            const auto layers = logText.find("offloaded ");
            if (layers == std::string::npos || layers + 10 >= logText.size() ||
                logText[layers + 10] < '1' || logText[layers + 10] > '9')
                throw std::runtime_error("Vulkan did not offload any model layers.");
        }
        g_loadedVulkan = vulkan;
        g_loadedContext = context;
        g_loadedModel = SelectedModel();
        std::lock_guard<std::mutex> lock(g_mutex);
        g_state.running = true;
        g_state.backend = vulkan.empty() ? "CPU" : "Vulkan";
        g_state.activeDevice = vulkan;
    } catch (...) { StopServer(); throw; }
}
bool EnoughRamForVulkan(int context) {
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    constexpr uint64_t mib = 1024 * 1024;
    const uint64_t reserve = (2304 + context / 4) * mib;
    const auto weights = FileSize(SelectedModel());
    return GlobalMemoryStatusEx(&memory) && memory.ullAvailPhys >= weights &&
        memory.ullAvailPhys - weights >= reserve;
}
std::string Prompt(const std::string& history, const std::string& thinking = "default", int receiveMs = 300000) {
    std::vector<std::string> items;
    if (history.size() > kMaxHistory || !json::ParseArray(history, &items) || items.empty() || items.size() > 256)
        throw std::runtime_error("This conversation is too large. Start a new chat or shorten it.");
    std::string messages = "[{\"role\":\"system\",\"content\":\"You are a helpful coding assistant. Answer clearly and accurately.\"}";
    std::string previous;
    for (const auto& item : items) {
        std::map<std::string, std::string> m;
        if (!json::ParseFlat(item, &m) || m.size() != 2 || !m.count("role") || !m.count("content") ||
            (m["role"] != "user" && m["role"] != "assistant") || m["role"] == previous ||
            (previous.empty() && m["role"] != "user")) throw std::runtime_error("Invalid conversation. Start a new chat.");
        previous = m["role"];
        messages += ",{\"role\":" + Quote(m["role"]) + ",\"content\":" + Quote(m["content"]) + "}";
    }
    if (previous != "user") throw std::runtime_error("A user message is required.");
    messages += "]";
    std::map<std::string, std::string> result;
    std::string body = "{\"messages\":" + messages;
    if (thinking != "default")
        body += std::string(",\"chat_template_kwargs\":{\"enable_thinking\":") + (thinking == "on" ? "true}" : "false}");
    if (!json::ParseObject(Local("/apply-template", body + "}", receiveMs), &result) || !result.count("prompt"))
        throw std::runtime_error("The engine could not format this conversation.");
    return result["prompt"];
}
int TokenCount(const std::string& prompt) {
    std::map<std::string, std::string> result;
    std::vector<std::string> tokens;
    if (!json::ParseObject(Local("/tokenize", "{\"content\":" + Quote(prompt) + ",\"add_special\":true,\"parse_special\":true}"), &result) ||
        !json::ParseArray(result["tokens"], &tokens)) throw std::runtime_error("Could not check this message's context length.");
    return int(tokens.size());
}
void Test(int receiveMs = 300000) {
    Phase("testing", "Testing a short reply…");
    auto prompt = Prompt("[{\"role\":\"user\",\"content\":\"Reply with just OK.\"}]", "off", receiveMs);
    std::map<std::string, std::string> result;
    if (!json::ParseObject(Local("/completion", "{\"prompt\":" + Quote(prompt) + ",\"n_predict\":12,\"temperature\":0,\"stream\":false}", receiveMs), &result) ||
        Trim(result["content"]).empty()) throw std::runtime_error("The model loaded but did not return a test reply. Retry.");
    Phase("ready", "Model tested. Ready to chat.");
}
void CALLBACK AbortVulkanTest(void* context, BOOLEAN) {
    static_cast<std::atomic<bool>*>(context)->store(true);
    InterruptServer();
}
void TestVulkan() {
    // A stalled GPU can leave the HTTP request open without returning any data.
    std::atomic<bool> timedOut{false};
    HANDLE timer = nullptr;
    if (!CreateTimerQueueTimer(&timer, nullptr, AbortVulkanTest, &timedOut,
            kVulkanTestTimeoutMs, 0, WT_EXECUTEONLYONCE))
        throw std::runtime_error("Could not start the Vulkan test timer.");
    std::exception_ptr failure;
    try { Test(kVulkanTestTimeoutMs); }
    catch (...) { failure = std::current_exception(); }
    // Wait out an in-flight callback before another engine can take its place.
    DeleteTimerQueueTimer(nullptr, timer, INVALID_HANDLE_VALUE);
    if (timedOut) throw std::runtime_error("Vulkan timed out during the test reply.");
    if (failure) std::rethrow_exception(failure);
}
void StartPreferred(int context, bool verify = false) {
    std::string device;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        device = g_state.device;
    }
    const bool manual = device != "auto" && device != "cpu";
    const bool tested = device == "auto" && !g_preferredVulkan.empty() &&
        g_benchmarkedModel == SelectedModel() && g_benchmarkedContext == context;
    const auto vulkan = manual ? device : tested ? g_preferredVulkan : std::string{};
    if (!vulkan.empty()) {
        if (g_failedVulkan == vulkan && Alive() && g_loadedVulkan.empty() &&
            g_loadedModel == SelectedModel() && g_loadedContext == context) return;
        try {
            const bool loaded = Alive() && g_loadedVulkan == vulkan && g_loadedModel == SelectedModel() &&
                g_loadedContext == context;
            if (!loaded && !IsNativeX64())
                throw std::runtime_error("This system cannot use the bundled Vulkan engine.");
            if (!loaded && tested) {
                StopServer();
                if (!EnoughRamForVulkan(context))
                    throw std::runtime_error("Too little free RAM to load the model with Vulkan.");
            }
            StartServer(context, vulkan);
            if (verify || !loaded) TestVulkan();
            g_failedVulkan.clear();
            std::lock_guard<std::mutex> lock(g_mutex);
            if (manual) g_state.comparison.clear();
            return;
        } catch (const std::exception& e) {
            StopServer();
            CheckCancel();
            g_failedVulkan = vulkan;
            if (tested) g_preferredVulkan.clear();
            std::lock_guard<std::mutex> lock(g_mutex);
            g_state.comparison = std::string("Using CPU. ") + e.what();
        }
    }
    StartServer(context);
    if (verify) Test();
}
double BenchmarkReply(int context) {
    std::string code = "Read the Python below and describe what calculate returns.\n";
    for (int i = 0; i < (std::min)(22, context / 64); ++i)
        code += "def calculate_" + std::to_string(i) + "(values):\n    return sum(x * x for x in values if x > 0)\n";
    const auto prompt = Prompt("[{\"role\":\"user\",\"content\":" + Quote(code) + "}]");
    const auto start = GetTickCount64();
    std::map<std::string, std::string> result;
    const auto response = Local("/completion", "{\"prompt\":" + Quote(prompt) +
        ",\"n_predict\":24,\"ignore_eos\":true,\"temperature\":0,\"cache_prompt\":false,\"stream\":false}", kVulkanTestTimeoutMs);
    if (!json::ParseObject(response, &result) || result["tokens_predicted"] != "24" ||
        result["truncated"] != "false" || Trim(result["content"]).empty())
        throw std::runtime_error("The engine did not complete the test reply.");
    return (std::max)(0.001, (GetTickCount64() - start) / 1000.0);
}
void CompareBackends(int context) {
    if (!IsGguf(SelectedModel())) throw std::runtime_error("Select a GGUF model first.");
    Phase("benchmarking", "Checking Vulkan support…");
    const auto devices = IsNativeX64() ? ProbeVulkan() : std::vector<VulkanDevice>{};
    CheckCancel();
    if (devices.empty()) throw std::runtime_error("The Vulkan engine could not find a supported GPU. Use CPU.");
    const auto& gpu = devices.front();
    StopServer();
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    constexpr uint64_t mib = 1024 * 1024;
    if (!EnoughRamForVulkan(context))
        throw std::runtime_error("There is too little free RAM for a Vulkan comparison with other apps open. Try closing apps or use a smaller model or context.");

    Phase("benchmarking", "Testing the selected model on CPU…");
    StartServer(context);
    const auto cpuSeconds = BenchmarkReply(context);
    CheckCancel();
    StopServer();
    std::string status;
    try {
        Phase("benchmarking", "Testing the same prompt with Vulkan…");
        StartServer(context, gpu.id);
        const auto gpuSeconds = BenchmarkReply(context);
        CheckCancel();
        const bool workspaceFits = GlobalMemoryStatusEx(&memory) && memory.ullAvailPhys >= 1536 * mib;
        if (workspaceFits && gpuSeconds <= cpuSeconds * 0.8) {
            g_preferredVulkan = gpu.id;
            g_benchmarkedModel = SelectedModel();
            g_benchmarkedContext = context;
            status = "Vulkan kept for this model and context. Test reply was " +
                std::to_string(int(100 * (1 - gpuSeconds / cpuSeconds))) + "% faster.";
        } else {
            status = workspaceFits ? "CPU kept. Vulkan did not cut test reply time by at least 20%."
                : "CPU kept. Vulkan left too little available RAM for other apps.";
        }
    } catch (const std::exception&) {
        CheckCancel();
        status = "CPU kept. Vulkan could not finish the test on this model and driver. Details: " +
            Narrow(EngineLog(true));
    }
    if (g_preferredVulkan.empty()) StartServer(context);
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_state.comparison = status;
    }
    Phase("ready", status);
}
void Chat(const std::string& history, int id, int context, const Generation& generation) {
    StartPreferred(context);
    Phase("prefill", "Checking context and reading your message…");
    const auto prompt = Prompt(history, generation.thinking);
    const int count = TokenCount(prompt);
    const int reserve = (std::min)({512, context / 4, generation.replyTokens + 8});
    Notify("{\"type\":\"lm-tokens\",\"requestId\":" + std::to_string(id) + ",\"tokens\":" + std::to_string(count) + "}");
    if (count + reserve > context) throw std::runtime_error("This conversation uses " + std::to_string(count) +
        " tokens. Your context is " + std::to_string(context) + ", with " + std::to_string(reserve) +
        " reserved for the reply. Increase context, shorten the text, or start a new chat. Nothing was truncated.");
    // Some templates prefill the opening marker, so raw completion streams only its contents.
    const auto promptEnd = prompt.find_last_not_of(" \t\r\n");
    const bool thinkingPrefilled = promptEnd != std::string::npos && promptEnd >= 6 &&
        prompt.compare(promptEnd - 6, 7, "<think>") == 0;
    std::string pending, output;
    bool stopped = false, limited = false, generating = false;
    uint64_t last = GetTickCount64();
    const auto flush = [&] {
        if (!output.empty()) {
            Notify("{\"type\":\"lm-delta\",\"requestId\":" + std::to_string(id) + ",\"text\":" + Quote(output) + "}");
            output.clear(); last = GetTickCount64();
        }
    };
    try {
        Http("http://127.0.0.1:" + std::to_string(g_port) + "/completion",
            "{\"prompt\":" + Quote(prompt) + ",\"n_predict\":" + std::to_string((std::min)(generation.replyTokens, context - count - 8)) +
            ",\"temperature\":" + std::to_string(generation.temperature / 100.0) +
            ",\"top_p\":" + std::to_string(generation.topP / 100.0) +
            ",\"stream\":true,\"cache_prompt\":true}", L"",
            [](DWORD code, HINTERNET) { if (code != 200) throw std::runtime_error("The model could not generate a reply (HTTP " + std::to_string(code) + ")."); },
            [&](const char* data, size_t n) {
                pending.append(data, n);
                if (pending.size() > 1024 * 1024) throw std::runtime_error("Invalid response from the local engine.");
                size_t end;
                while ((end = pending.find('\n')) != std::string::npos) {
                    const auto line = pending.substr(0, end); pending.erase(0, end + 1);
                    if (line.rfind("data: ", 0) != 0) continue;
                    if (Trim(line.substr(6)) == "[DONE]") { stopped = true; continue; }
                    std::map<std::string, std::string> event;
                    if (!json::ParseObject(line.substr(6), &event)) throw std::runtime_error("Invalid response from the local engine.");
                    if (event.count("error")) throw std::runtime_error("Generation failed. Try a smaller context or restart the model.");
                    const auto& content = event["content"];
                    if (!generating && !content.empty()) {
                        if (thinkingPrefilled) output = "<think>";
                        generating = true;
                        Phase("generating", "Writing a reply…");
                    }
                    output += content;
                    if (event["stop"] == "true") { stopped = true; limited = event["stop_type"] == "limit"; }
                    if (GetTickCount64() - last >= 40 || output.size() > 4096) flush();
                }
            });
        if (!stopped) throw std::runtime_error("The reply was interrupted. You can retry your message.");
    } catch (...) { flush(); throw; }
    flush();
    Phase("ready", limited ? "Reply reached its token limit. Ask the model to continue." : "Ready to chat.");
}
void Initialize() {
    if (g_initialized) return;
    g_initialized = true;
    g_window = overlay::Hwnd();
    const auto settings = SettingsFile();
    int context = int(GetPrivateProfileIntW(L"LM", L"Context", kDefaultContext, settings.c_str()));
    if (context < 512 || context > 32768) context = kDefaultContext;
    const auto selected = SavedModel();
    if (!selected.empty() && IsGguf(selected)) g_selected = selected;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_state.context = context;
    ParseGeneration(ReadSetting(L"Generation", L""), &g_state.generation);
    auto device = ReadSetting(L"Device", L"auto");
    if (device == "cpu" || (device.rfind("Vulkan", 0) == 0 && device.size() > 6 &&
        device.find_first_not_of("0123456789", 6) == std::string::npos))
        g_state.device = std::move(device);
    g_state.model = IsGguf(SelectedModel());
    g_state.phase = g_state.model ? "downloaded" : "missing";
    g_state.downloaded = FileSize(Model()) == kModelBytes ? kModelBytes : (std::min)(FileSize(Model() + L".part"), kModelBytes);
}
} // namespace

void Drain() {
    std::deque<std::string> events;
    { std::lock_guard<std::mutex> lock(g_mutex); events.swap(g_events); }
    for (const auto& event : events) ui::PostToUi(event);
    if(!g_busy && g_stopRequested.exchange(false)) { OnMessage({{"type","lm-unload"}}); return; }
    if (g_initialized) Publish();
}
void OnMessage(const std::map<std::string, std::string>& m) {
    Initialize();
    const auto get = [&](const char* key) { const auto it = m.find(key); return it == m.end() ? std::string() : it->second; };
    auto type = get("type");
    if (type == "lm-scan" || type == "lm-scan-gpus") ScanHardware();
    if (type == "lm-scan-gpus") return;
    if (type == "lm-ready") {
        bool devicesScanned;
        { std::lock_guard<std::mutex> lock(g_mutex); devicesScanned = g_state.devicesScanned; }
        if (!devicesScanned) ScanHardware();
        Drain();
        if(g_scanned) {
            std::lock_guard<std::mutex> lock(g_mutex);
            std::string list="[";
            for(const auto& model:g_models) {
                if(list.size()>1)list+=",";
                list+="{\"path\":"+Quote(Narrow(model.path))+",\"name\":"+Quote(model.name)+",\"source\":"+Quote(model.source)+"}";
            }
            ui::PostToUi("{\"type\":\"lm-models\",\"models\":"+list+"]}");
        }
        if(g_busy || g_scanned)return;
        type="lm-scan";
    }
    if (type == "lm-cancel") { g_cancel = true; return; }
    if (type == "lm-unload" && g_busy) { g_stopRequested=true;g_cancel=true;InterruptServer();return; }
    if (g_busy) { Publish(); return; }
    if (g_worker.joinable()) g_worker.join();
    int context;
    Generation generation;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        context = g_state.context;
        generation = g_state.generation;
        if (type == "lm-benchmark" && g_state.device != "auto") return;
    }
    const auto save = [&](const wchar_t* key, const std::string& value) {
        if (SaveSetting(key, value)) return true;
        { std::lock_guard<std::mutex> lock(g_mutex); g_state.error = "Could not save model settings."; }
        Publish();
        return false;
    };
    if (type == "lm-generation") {
        const auto values = get("temperature") + " " + get("topP") + " " + get("replyTokens") + " " + get("thinking");
        if (!ParseGeneration(values, &generation) || !save(L"Generation", values)) return;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_state.generation = generation;
            g_state.error.clear();
        }
        Publish();
        return;
    }
    if (type == "lm-backend" || type == "lm-cpu") {
        auto device = type == "lm-cpu" ? std::string("cpu") : get("device");
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (device == g_state.device) return;
            if (device != "auto" && device != "cpu" &&
                std::none_of(g_state.devices.begin(), g_state.devices.end(),
                    [&](const VulkanDevice& gpu) { return gpu.id == device; })) return;
        }
        if (!save(L"Device", device)) return;
        { std::lock_guard<std::mutex> lock(g_mutex); g_state.device = std::move(device); }
    } else if (type == "lm-context") {
        if (!json::ParseInt(get("context"), 512, 32768, &context)) return;
        if (!save(L"Context", std::to_string(context))) return;
        { std::lock_guard<std::mutex> lock(g_mutex); g_state.context = context; }
    } else if (type != "lm-benchmark" && type != "lm-cpu" && type != "lm-download" && type != "lm-start" && type != "lm-send" && type != "lm-unload" && type != "lm-scan" && type != "lm-select" && type != "lm-add") return;
    int id = 0;
    const auto history = get("history");
    const auto selected = Widen(get("path"));
    if (type == "lm-send" && (!json::ParseInt(get("requestId"), 1, 1000000000, &id) || history.size() > kMaxHistory)) return;
    g_cancel = false; g_busy = true;
    g_chatActive = id != 0;
    { std::lock_guard<std::mutex> lock(g_mutex); g_state.error.clear(); }
    if (type == "lm-benchmark" || type == "lm-cpu" || type == "lm-backend" || type == "lm-context" || type == "lm-select" ||
        type == "lm-add" || type == "lm-download") {
        g_preferredVulkan.clear();
        g_failedVulkan.clear();
        std::lock_guard<std::mutex> lock(g_mutex);
        g_state.comparison.clear();
    }
    Publish();
    try {
        g_worker = std::thread([type, context, id, history, selected, generation] {
            bool ok = false;
            std::string error;
            try {
                if (type == "lm-unload") { StopServer(); Phase(IsGguf(SelectedModel())?"downloaded":"missing", "Model stopped. Downloaded files are kept."); }
                else if(type=="lm-scan")ScanModels();
                else if(type=="lm-benchmark")CompareBackends(context);
                else if (type == "lm-backend" || type == "lm-cpu") {
                    if (Alive()) StartPreferred(context, true);
                    else Phase(IsGguf(SelectedModel()) ? "downloaded" : "missing", "Acceleration saved.");
                }
                else if(type=="lm-select" || type=="lm-add") {
                    if(selected.empty() || selected.size()>32000 || selected.find(L'\0')!=std::wstring::npos || !IsGguf(selected))
                        throw std::runtime_error("Select an existing GGUF model file.");
                    if(type=="lm-select") {
                        bool known=false;
                        for(const auto& model:g_models)if(model.path==selected)known=true;
                        if(!known)throw std::runtime_error("That model is no longer in the detected list. Scan again or add its path.");
                    }
                    StopServer();
                    if(!SaveModel(selected))
                        throw std::runtime_error("Could not save your model selection.");
                    {std::lock_guard<std::mutex> lock(g_mutex);g_selected=selected;g_state.model=true;}
                    ScanModels();
                    Phase("downloaded","Model selected. Press Start model to load it.");
                }
                else if (type == "lm-context") {
                    const bool running = Alive();
                    StopServer();
                    if (running) StartPreferred(context, true);
                    else Phase(IsGguf(SelectedModel()) ? "downloaded" : "missing", "Context length saved.");
                } else if (type == "lm-download") {
                    StopServer();Download();
                    {std::lock_guard<std::mutex> lock(g_mutex);g_selected.clear();}
                    SaveModel(Model());
                    ScanModels();StartPreferred(context, true);
                }
                else if (type == "lm-start") {
                    if (!IsGguf(SelectedModel())) throw std::runtime_error("Select an existing GGUF file or download Qwen.");
                    if(SelectedModel()==Model())Verify(Model());
                    StartPreferred(context, true);
                    SaveModel(SelectedModel());
                }
                else Chat(history, id, context, generation);
                ok = true;
            } catch (const std::exception& e) {
                const bool cancelled = g_cancel;
                error = cancelled ? "" : e.what();
                const bool running = Alive();
                if (!running) StopServer();
                std::lock_guard<std::mutex> lock(g_mutex);
                g_state.running = running;
                g_state.model = IsGguf(SelectedModel());
                g_state.phase = running ? "ready" : g_state.model ? "downloaded" : "missing";
                g_state.detail = cancelled ? "Stopped. Your download and text are kept." : "";
                g_state.error = error;
                g_state.speed = 0;
            }
            if(g_stopRequested.exchange(false)) {
                StopServer();Phase(IsGguf(SelectedModel())?"downloaded":"missing","Model stopped. Downloaded files are kept.");
            }
            g_chatActive = false;
            if (id) Notify("{\"type\":\"lm-done\",\"requestId\":" + std::to_string(id) +
                ",\"ok\":" + (ok ? "true" : "false") + ",\"cancelled\":" + (g_cancel ? "true" : "false") + ",\"error\":" + Quote(error) + "}");
            g_busy = false;
            Wake();
        });
    } catch (...) {
        g_chatActive = false;
        g_busy = false;
        { std::lock_guard<std::mutex> lock(g_mutex); g_state.error = "Could not start the model worker. Retry."; }
        Publish();
    }
}
void ScanHardware() {
    Initialize();
    if (g_hardwareBusy.exchange(true)) return;
    Wake();
    if (g_hardwareWorker.joinable()) g_hardwareWorker.join();
    try {
        g_hardwareWorker = std::thread([] {
            std::string result;
            try { result = HardwareSnapshot(); }
            catch (...) { result = "{\"type\":\"hardware-result\",\"error\":true}"; }
            g_hardwareBusy = false;
            Notify(result);
        });
    } catch (...) {
        g_hardwareBusy = false;
        Notify("{\"type\":\"hardware-result\",\"error\":true}");
    }
}
void Cleanup() {
    if (g_hardwareWorker.joinable()) g_hardwareWorker.join();
    g_cancel = true;
    InterruptServer();
    if (g_worker.joinable()) g_worker.join();
    StopServer();
    std::lock_guard<std::mutex> lock(g_mutex);
    g_events.clear(); g_initialized = false; g_busy = false; g_window = nullptr;
    g_chatActive = false;
    g_failedVulkan.clear();g_preferredVulkan.clear();g_benchmarkedModel.clear();g_benchmarkedContext=0;
    g_models.clear();g_selected.clear();g_scanned=false;g_stopRequested=false;g_state=State{};
}
bool ChatActive() { return g_chatActive; }
void StartSelected() { OnMessage({{"type","lm-start"}}); }
void Stop() { OnMessage({{"type","lm-unload"}}); }
} // namespace cronq::lm
