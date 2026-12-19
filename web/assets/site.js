'use strict';
const base = new URL('./firmware/', document.baseURI);
const targetName = 'Local Desk AI Assistant';
const expected = [
  {id:'factory', manifest:'manifest.json', file:'local-desk-ai.factory.bin', offset:0},
  {id:'update', manifest:'manifest-update.json', file:'local-desk-ai.update.bin', offset:65536}
];
const voiceFile = 'local-desk-ai-voice-windows.zip';
const byId = id => document.getElementById(id);
async function getJSON(name) {
  const response = await fetch(new URL(name, base), {cache:'no-store'});
  if (!response.ok) throw new Error('Release not published');
  return response.json();
}
function validFile(info, name) {
  const entry = info.files?.[name];
  return !!entry && /^[a-f0-9]{64}$/.test(entry.sha256) && Number.isSafeInteger(entry.bytes) && entry.bytes > 0;
}
function state(id, ready, message) {
  const label = byId(id+'Status');
  label.textContent = message;
  label.classList.toggle('ready',ready);
  label.classList.toggle('missing',!ready);
  byId(id+'Actions').hidden = !ready;
}
async function checkRelease() {
  try {
    const info = await getJSON('build-info.json');
    if (info.name !== targetName || info.chip !== 'ESP32-S3' || info.environment !== 'crowpanel_v12_local_ai' || !/^\d+\.\d+\.\d+(?:\+g[0-9a-f]{7})?$/.test(info.version)) throw new Error('Invalid release metadata');
    const manifests = await Promise.all(expected.map(option => getJSON(option.manifest)));
    expected.forEach((option, i) => {
      const m = manifests[i], builds = m.builds, parts = builds?.[0]?.parts;
      if (m.name !== targetName || m.version !== info.version || m.new_install_prompt_erase !== true || builds?.length !== 1 || builds[0].chipFamily !== 'ESP32-S3' || parts?.length !== 1 || parts[0].path !== option.file || parts[0].offset !== option.offset || !validFile(info, option.file)) throw new Error('Invalid or mismatched installer manifest');
    });
    if (!validFile(info, voiceFile)) throw new Error('Missing Voice companion metadata');
    byId('releaseVersion').textContent = 'Firmware v'+info.version;
    byId('releaseVersion').classList.add('ready');
    expected.forEach(option => state(option.id,true,'Firmware ready · '+(info.files[option.file].bytes/1048576).toFixed(2)+' MiB'));
    state('voice',true,'Windows companion ready');
    byId('releaseLinks').hidden = false;
    if (!window.isSecureContext || !('serial' in navigator)) {
      document.querySelectorAll('[data-enable]').forEach(button => button.hidden = true);
      byId('browserStatus').textContent = 'Browser flashing requires HTTPS and desktop Chrome or Edge with Web Serial. You can still download the firmware.';
    }
  } catch (error) {
    byId('releaseVersion').textContent = 'Firmware not available yet';
    byId('releaseVersion').classList.remove('ready');
    expected.forEach(option => state(option.id,false,'No verified firmware in this deployment.'));
    state('voice',false,'Companion is not available in this deployment.');
    byId('releaseLinks').hidden = true;
  }
}
let loading = false;
async function enableInstaller() {
  if (loading) return;
  loading = true;
  const buttons = [...document.querySelectorAll('[data-enable]')];
  buttons.forEach(b => {b.disabled = true; b.textContent = 'Loading installer…';});
  try {
    // Pin the reviewed major/minor/patch. No external code is loaded until requested.
    await import('https://unpkg.com/esp-web-tools@10.4.0/dist/web/install-button.js?module');
    if (!customElements.get('esp-web-install-button')) throw new Error('Installer did not initialize');
    document.querySelectorAll('esp-web-install-button').forEach(el => el.hidden = false);
    buttons.forEach(b => b.hidden = true);
    byId('browserStatus').textContent = 'Browser installer ready. Choose Factory installation or Update firmware above.';
  } catch (error) {
    buttons.forEach(b => {b.disabled = false; b.textContent = 'Retry browser installer';});
    byId('browserStatus').textContent = 'Browser installer could not load. Download the .bin or try again.';
    loading = false;
  }
}
document.querySelectorAll('[data-enable]').forEach(button => button.addEventListener('click',enableInstaller));
checkRelease();
