'use strict';
(() => {
  const $ = id => document.getElementById(id);
  const host = window.chrome?.webview;
  if (!host) return;

  // Approximate peak working sets in MiB for text-only Q4_K_M at 4096 tokens.
  const models = [
    {name:'Qwen2.5-Coder 1.5B', memory:2176, storage:950},
    {name:'Qwen3.5 2B', memory:2850, storage:1250},
    {name:'Qwen3.5 4B', memory:4550, storage:2650},
    {name:'Qwen2.5-Coder 7B', memory:6400, storage:4500}
  ];
  const labels = ['Too tight', 'Likely to lag', 'Tight fit', 'Comfortable', 'Ample headroom'];
  const gib = mib => (mib / 1024).toFixed(1) + ' GiB';
  let active = false;

  function scan() {
    $('hardware-status').hidden = false;
    $('hardware-status').textContent = 'Checking this PC…';
    $('hardware-results').hidden = true;
    $('hardware-refresh').disabled = true;
    host.postMessage({type:'hardware-scan'});
  }

  function render(hardware) {
    $('hardware-refresh').disabled = false;
    if (hardware.error || !hardware.ram) {
      $('hardware-status').textContent = 'Windows did not return a memory reading. Try scanning again.';
      return;
    }

    // Use the tighter bound of a clean Windows workspace or current RAM headroom.
    // Current available RAM already accounts for apps that are open.
    const budget = Math.max(0, Math.min(hardware.ram - 4608, hardware.available - 1536));
    const scores = models.map((model, index) => {
      const ratio = budget / model.memory;
      const memoryScore = ratio >= 1.4 ? 5 : ratio >= 1.12 ? 4 : ratio >= 1 ? 3 : ratio >= 0.75 ? 2 : 1;
      // Thread count is a weak proxy. Only lower scores on clearly constrained CPUs.
      const cpuLimit = hardware.emulated || hardware.threads < 4 ? (index >= 2 ? 2 : 3)
        : hardware.threads < 8 && index >= 2 ? 3 : 5;
      return Math.min(memoryScore, cpuLimit);
    });
    // Prefer the newer Qwen3.5 4B as the quality/speed choice for notebooks.
    const recommendation = [3, 2, 1, 0].find(index => scores[index] >= 4);
    const pick = $('hardware-pick');
    const note = $('hardware-pick-note');
    if (recommendation === undefined) {
      pick.textContent = 'No comfortable fit right now';
      note.textContent = scores[0] >= 3 ? 'The 1.5B is closest. Use a shorter context or free some RAM.'
        : 'Try freeing RAM and scanning again. The 1.5B needs the least memory.';
    } else {
      pick.textContent = models[recommendation].name;
      note.textContent = recommendation === 3 ? 'The strongest coding model in this set that meets the estimated memory and workspace budget.'
        : recommendation === 2 ? 'A capable notebook choice with lower memory use than the 7B.'
        : recommendation === 1 ? 'A practical step up from the 1.5B within this PC’s memory budget.'
        : 'Leaves more room for your workspace. Check its notebook answers carefully.';
    }
    const gpuName = hardware.gpu || 'a compatible GPU';
    if (hardware.vulkan && recommendation !== undefined) {
      $('hardware-gpu').textContent =
        `Start on CPU. Vulkan found ${gpuName}. Compare CPU and Vulkan in Local models once you have your GGUF.`;
    } else if (hardware.vulkan) {
      $('hardware-gpu').textContent =
        `Vulkan found ${gpuName}. Leave acceleration off for now. Free up RAM and scan again before testing a model.`;
    } else {
      $('hardware-gpu').textContent = hardware.emulated ? 'Use CPU. This x64 app runs under emulation on this PC.'
        : 'Use CPU. The bundled engine did not detect a usable Vulkan GPU.';
    }
    const list = $('hardware-models');
    list.replaceChildren(...models.map((model, index) => {
      const row = document.createElement('li');
      row.className = 'hardware-model';
      const name = document.createElement('strong');
      name.textContent = model.name;
      const score = document.createElement('span');
      score.className = 'hardware-score';
      score.dataset.fit = scores[index] >= 4 ? 'good' : scores[index] >= 2 ? 'tight' : 'poor';
      score.textContent = `${scores[index]}/5 · ${labels[scores[index] - 1]}`;
      row.append(name, score);
      return row;
    }));
    const space = $('hardware-space');
    const shortOnDisk = recommendation !== undefined && hardware.disk > 0 &&
      hardware.disk < models[recommendation].storage + 1024;
    space.hidden = !shortOnDisk;
    space.textContent = 'Free space on the app drive is low. Use another drive for the GGUF or free some space.';
    $('hardware-spec').textContent = [
      hardware.gpu,
      hardware.cpu || `${hardware.threads} CPU threads`,
      `${gib(hardware.ram)} RAM · ${gib(hardware.available)} available`,
      `${gib(budget)} conservative model budget`,
      hardware.disk > 0 ? `${gib(hardware.disk)} free on the app drive` : ''
    ].filter(Boolean).join(' · ');
    $('hardware-status').hidden = true;
    $('hardware-results').hidden = false;
  }

  window.addEventListener('cronq-app-state', event => {
    const next = event.detail.app === 'hardware';
    if (next && !active) scan();
    active = next;
  });
  host.addEventListener('message', event => {
    if (event.data?.type === 'hardware-result') render(event.data);
  });
  $('hardware-refresh').addEventListener('click', scan);
})();
