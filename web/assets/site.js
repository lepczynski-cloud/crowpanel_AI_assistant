'use strict';

const byId = id => document.getElementById(id);
const options = {
  factory: {
    manifest: 'manifest.json',
    expectedParts: [['local-desk-ai.factory.bin', 0]]
  },
  update: {
    manifest: 'manifest-update.json',
    expectedParts: [['local-desk-ai.update.bin', 65536]]
  }
};

function state(id, ready, text) {
  const status = byId(id + 'Status');
  const actions = byId(id + 'Actions');
  if (!status || !actions) return;
  status.textContent = text;
  status.classList.toggle('ready', ready);
  status.classList.toggle('missing', !ready);
  actions.hidden = !ready;
}

function validDigest(value) {
  return typeof value === 'string' && /^[0-9a-f]{64}$/.test(value);
}

function validFile(info, name) {
  const file = info.files && info.files[name];
  return file && Number.isInteger(file.bytes) && file.bytes > 0 && validDigest(file.sha256);
}

function sameParts(actual, expected) {
  if (!Array.isArray(actual) || actual.length !== expected.length) return false;
  return expected.every(([path, offset], index) =>
    actual[index] && actual[index].path === path && actual[index].offset === offset
  );
}

async function getJson(path) {
  const response = await fetch(path, {cache: 'no-store'});
  if (!response.ok) throw new Error('HTTP ' + response.status);
  return response.json();
}

function setVersion(version) {
  byId('releaseVersion').textContent = 'Firmware v' + version;
  byId('releaseVersion').classList.add('ready');
  byId('heroRelease').textContent = 'Firmware v' + version;
  byId('featureVersion').textContent = 'v' + version;
}

async function checkRelease() {
  try {
    const info = await getJson('./firmware/build-info.json');
    if (info.name !== 'Local Desk AI Assistant' || info.chip !== 'ESP32-S3' ||
        info.environment !== 'crowpanel_v12_local_ai' ||
        !/^\d+\.\d+\.\d+(?:[-+][0-9A-Za-z.-]+)?$/.test(info.version || '') ||
        !/^\d+\.\d+\.\d+(?:-[0-9A-Za-z.-]+)?$/.test(info.release_version || '') ||
        (info.version !== info.release_version &&
         !info.version.startsWith(info.release_version + '+g')) ||
        info.normal_update_preserves_settings !== true) {
      throw new Error('Unexpected release metadata');
    }

    for (const [id, option] of Object.entries(options)) {
      const manifest = await getJson('./firmware/' + option.manifest);
      const build = Array.isArray(manifest.builds) ? manifest.builds[0] : null;
      if (manifest.name !== info.name || manifest.version !== info.version ||
          !build || build.chipFamily !== 'ESP32-S3' ||
          !sameParts(build.parts, option.expectedParts) ||
          option.expectedParts.some(([name]) => !validFile(info, name))) {
        throw new Error('Invalid or mismatched installer manifest');
      }

      const bytes = option.expectedParts.reduce((sum, [name]) => sum + info.files[name].bytes, 0);
      state(id, true, 'Firmware ready · ' + (bytes / 1048576).toFixed(2) + ' MiB');
    }

    setVersion(info.release_version);
    byId('releaseLinks').hidden = false;

    if (!window.isSecureContext || !('serial' in navigator)) {
      document.querySelectorAll('[data-enable]').forEach(button => { button.hidden = true; });
      byId('browserStatus').textContent = 'Browser flashing requires HTTPS and desktop Chrome or Edge with Web Serial. The binaries remain available for download.';
    }
  } catch (error) {
    byId('releaseVersion').textContent = 'Firmware not available yet';
    byId('releaseVersion').classList.remove('ready');
    byId('heroRelease').textContent = 'Build unavailable';
    byId('featureVersion').textContent = 'not published';
    for (const id of Object.keys(options)) {
      state(id, false, 'No verified firmware in this deployment.');
    }
    byId('releaseLinks').hidden = true;
  }
}

let loading = false;
async function enableInstaller() {
  if (loading) return;
  loading = true;
  const buttons = [...document.querySelectorAll('[data-enable]')];
  buttons.forEach(button => {
    button.disabled = true;
    button.textContent = 'Loading installer…';
  });

  try {
    await import('https://unpkg.com/esp-web-tools@10.4.0/dist/web/install-button.js?module');
    if (!customElements.get('esp-web-install-button')) {
      throw new Error('Installer did not initialize');
    }
    document.querySelectorAll('esp-web-install-button').forEach(element => { element.hidden = false; });
    buttons.forEach(button => { button.hidden = true; });
    byId('browserStatus').textContent = 'Browser installer ready. Choose Factory installation or Update firmware above.';
  } catch (error) {
    buttons.forEach(button => {
      button.disabled = false;
      button.textContent = 'Retry browser installer';
    });
    byId('browserStatus').textContent = 'Browser installer could not load. Download the .bin or try again.';
    loading = false;
  }
}

document.querySelectorAll('[data-enable]').forEach(button => {
  button.addEventListener('click', enableInstaller);
});

checkRelease();
