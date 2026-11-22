// Opt-in integration fixture: real WinHTTP resume/hash, CPU process, template,
// token counting, streaming, context rejection, and lifecycle. No user profile touched.
// Run lm_runtime_test --copied <path> to exercise an existing model offline.
// Add --compare after --copied <path> to exercise the real Vulkan comparison.
// Run lm_runtime_test --download to exercise the pinned 986 MB download.
#include "common.h"
#include "lm.h"
#include "jsonlite.h"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <stdexcept>
#include <vector>

namespace {
std::wstring directory;
HWND window = nullptr;
std::map<std::string,std::string> state;
std::vector<std::map<std::string,std::string>> events;
std::vector<std::string> models;
std::string lastPhase;
}
namespace cronq {
std::wstring Widen(const std::string& s) {
    const int n=MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),nullptr,0);
    std::wstring result(n,0);MultiByteToWideChar(CP_UTF8,0,s.data(),int(s.size()),result.data(),n);return result;
}
std::string Narrow(const std::wstring& s) {
    const int n=WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);
    std::string result(n,0);WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),result.data(),n,nullptr,nullptr);return result;
}
std::string Trim(const std::string& s) {
    const auto start=s.find_first_not_of(" \r\n\t"),end=s.find_last_not_of(" \r\n\t");
    return start==std::string::npos?std::string():s.substr(start,end-start+1);
}
std::wstring DataDir() { return directory; }
namespace overlay { HWND Hwnd() { return window; } }
namespace ui {
void PostToUi(const std::string& text) {
    std::map<std::string,std::string> value;
    if(!json::ParseObject(text,&value))throw std::runtime_error("Invalid LM event JSON");
    if(value["type"]=="lm-state") {
        state=value;
        if(lastPhase!=state["phase"]) {lastPhase=state["phase"];std::printf("phase: %s\n",lastPhase.c_str());std::fflush(stdout);}
    } else if(value["type"]=="lm-models")json::ParseArray(value["models"],&models);
    else events.push_back(value);
}
}
}
namespace {
void Check(bool ok,const char* message) {if(!ok)throw std::runtime_error(message);}
void Wait(const std::function<bool()>& predicate,unsigned timeout=30000) {
    const auto deadline=GetTickCount64()+timeout;
    while(GetTickCount64()<deadline) {
        cronq::lm::Drain();
        MSG message;while(PeekMessageW(&message,nullptr,0,0,PM_REMOVE))DispatchMessageW(&message);
        if(predicate())return;
        Sleep(20);
    }
    throw std::runtime_error("Timed out waiting for local model worker");
}
void Idle(unsigned timeout=30000) {Wait([]{return state["busy"]=="false";},timeout);}
void Send(const char* type) {cronq::lm::OnMessage({{"type",type}});}
void Chat(const std::string& prompt,int id) {
    events.clear();
    const auto history="[{\"role\":\"user\",\"content\":\""+cronq::json::Escape(prompt)+"\"}]";
    cronq::lm::OnMessage({{"type","lm-send"},{"requestId",std::to_string(id)},{"history",history}});
}
std::map<std::string,std::string> Done(int id) {
    for(const auto& event:events) {
        auto t=event.find("type"),r=event.find("requestId");
        if(t!=event.end() && r!=event.end() && t->second=="lm-done" && r->second==std::to_string(id))return event;
    }
    throw std::runtime_error("Missing completion event");
}
}
int main(int argc,char** argv) {
    wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);
    directory=std::wstring(temp)+L"cronq-lm-test-"+std::to_wstring(GetCurrentProcessId());
    std::filesystem::create_directories(directory);
    SetEnvironmentVariableW(L"USERPROFILE",directory.c_str());
    SetEnvironmentVariableW(L"OLLAMA_MODELS",nullptr);
    SetEnvironmentVariableW(L"HF_HUB_CACHE",nullptr);SetEnvironmentVariableW(L"HF_HOME",nullptr);
    window=CreateWindowW(L"STATIC",L"LM test",0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
    int result=0;
    try {
        // Detection must understand both .gguf paths and Ollama digest manifests.
        const auto studio=std::filesystem::path(directory)/L".lmstudio"/L"models"/L"fixture";
        std::filesystem::create_directories(studio);
        std::ofstream(studio/L"existing.gguf",std::ios::binary)<<"GGUFfixture";
        const auto ollama=std::filesystem::path(directory)/L".ollama"/L"models";
        const auto manifest=ollama/L"manifests"/L"registry.ollama.ai"/L"library"/L"existing";
        std::filesystem::create_directories(manifest);std::filesystem::create_directories(ollama/L"blobs");
        const std::string digest(64,'a');
        std::ofstream(ollama/L"blobs"/cronq::Widen("sha256-"+digest),std::ios::binary)<<"GGUFfixture";
        std::ofstream(manifest/L"latest")<<"{\"layers\":[{\"mediaType\":\"application/vnd.ollama.image.model\",\"digest\":\"sha256:"<<digest<<"\",\"size\":11}]}";
        cronq::lm::ScanHardware();
        Wait([] {
            for (const auto& event : events)
                if (event.at("type") == "hardware-result") return true;
            return false;
        });
        const auto& hardware = events.back();
        Check(hardware.at("type") == "hardware-result" && std::stoull(hardware.at("ram")) > 0
            && std::stoul(hardware.at("threads")) > 0, "Hardware scan did not report RAM and CPU threads");
        const bool vulkan = hardware.at("vulkan") == "true";
        std::printf("PASS: hardware scan (Vulkan: %s, GPU: %s)\n",
            vulkan ? "detected" : "unavailable", hardware.at("gpu").c_str());
        Send("lm-ready");Idle();
        Check(models.size()==2,"Existing models were not detected");
        Check(state["model"]=="true","Existing model was not selectable");
        Check(state["context"] == "4096", "New installations should default to 4096 tokens");
        cronq::lm::OnMessage({{"type","lm-context"},{"context","3072"}});Idle();
        Check(state["context"]=="3072","Context was not saved");
        Check(state["running"]=="false","Changing unloaded context unexpectedly started a model");
        std::puts("PASS: model discovery and unloaded context settings");
        const bool copied = argc > 2 && std::string(argv[1]) == "--copied";
        const bool download = argc > 1 && std::string(argv[1]) == "--download";
        if (copied || download) {
            cronq::lm::OnMessage({{"type","lm-context"},{"context","1000"}});Idle();
            Check(state["context"] == "1000", "Exact context length was not saved");
            if (copied) {
                const auto downloads = std::filesystem::path(directory) / L"Downloads";
                std::filesystem::create_directories(downloads);
                const auto model = downloads / L"Copied Qwen \u6a21\u578b.gguf";
                std::filesystem::copy_file(std::filesystem::path(cronq::Widen(argv[2])), model);
                Send("lm-scan"); Idle();
                auto found = std::find_if(models.begin(), models.end(), [](const auto& entry) {
                    std::map<std::string,std::string> value;
                    return cronq::json::ParseObject(entry, &value) && value["source"] == "Downloads";
                });
                Check(found != models.end(), "Copied model was not found in Downloads");
                std::map<std::string,std::string> value;
                cronq::json::ParseObject(*found, &value);
                cronq::lm::OnMessage({{"type","lm-select"},{"path",value["path"]}});Idle();
                cronq::lm::Cleanup();
                cronq::lm::StartSelected();Idle(180000);
                if (!state["error"].empty()) throw std::runtime_error(state["error"]);
                Check(state["running"] == "true", "Copied model did not pass the startup test");
                std::puts("PASS: discover, select and start the copied model offline after restart");
            } else {
            const auto installed=std::filesystem::path(directory)/L"lm"/L"qwen2.5-coder-1.5b-q4_k_m.gguf";
            const auto cache=argc>2?std::filesystem::path(cronq::Widen(argv[2])):std::filesystem::path();
            if(!cache.empty() && std::filesystem::exists(cache)) {
                std::filesystem::copy_file(cache,installed,std::filesystem::copy_options::overwrite_existing);
                Send("lm-download");Idle(180000);
            } else {
            Send("lm-download");
            Wait([]{return std::strtoull(state["downloaded"].c_str(),nullptr,10)>1048576 || state["busy"]=="false";},120000);
            Check(state["busy"]=="true",state["error"].c_str());
            Send("lm-cancel");Idle();
            const auto partial=std::filesystem::path(directory)/L"lm"/L"qwen2.5-coder-1.5b-q4_k_m.gguf.part";
            Check(std::filesystem::file_size(partial)>0,"Cancelled download did not retain partial data");
            Send("lm-download");Idle(900000);
            }
            if(!state["error"].empty())throw std::runtime_error(state["error"]);
            Check(state["running"]=="true" && state["phase"]=="ready","Downloaded model did not pass its startup test");
            if(!cache.empty() && !std::filesystem::exists(cache))std::filesystem::copy_file(installed,cache);
            std::puts("PASS: interrupted download resumed, verified and tested");
            }
            if (copied && argc > 3 && std::string(argv[3]) == "--compare") {
                Check(vulkan, "A Vulkan device is required for this integration test");
                Send("lm-benchmark");
                Idle(300000);
                if (!state["error"].empty()) throw std::runtime_error(state["error"]);
                std::printf("Comparison: %s\n", state["comparison"].c_str());
                Check(state["running"] == "true" && !state["comparison"].empty(),
                    "Backend comparison did not return a usable model");
                Check(state["comparison"].find("could not finish") == std::string::npos,
                    "Vulkan did not finish the test prompt");
            }
            Chat("Say hello in one short sentence.",1);Idle(180000);
            Check(Done(1)["ok"]=="true","Streaming chat failed");
            bool delta=false;for(const auto& event:events)if(event.at("type")=="lm-delta" && !event.at("text").empty())delta=true;
            Check(delta,"Chat returned no streamed text");
            Chat(std::string(100000,'z'),2);Idle(180000);
            if(Done(2)["ok"]!="false" || Done(2)["error"].find("Nothing was truncated")==std::string::npos)
                throw std::runtime_error("Oversized context was not rejected correctly: "+Done(2)["error"]);
            cronq::lm::OnMessage({{"type","lm-context"},{"context","1024"}});Idle(180000);
            Check(state["running"]=="true" && state["context"]=="1024","Context change did not restart and test the model");
            Chat("Write a long explanation of sorting algorithms.",3);
            Wait([]{for(const auto& event:events)if(event.at("type")=="lm-delta")return true;return state["busy"]=="false";},180000);
            cronq::lm::Stop();Idle();
            Check(state["running"]=="false","Stop did not unload the app-owned model");
            cronq::lm::StartSelected();Idle(180000);
            Check(state["running"]=="true","Background restart failed");
            cronq::lm::Stop();Idle();
            std::puts("PASS: streaming, context rejection, restart and stop during inference");
        }
    } catch(const std::exception& e) {std::fprintf(stderr,"FAIL: %s\n",e.what());result=1;}
    cronq::lm::Cleanup();
    if(window)DestroyWindow(window);
    std::error_code error;std::filesystem::remove_all(directory,error);
    return result;
}
