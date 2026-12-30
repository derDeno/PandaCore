"use strict";

const $ = selector => document.querySelector(selector);
function englishText(value, values = {}) {
  const substitutions = typeof values === 'function' ? values(englishText) : values;
  return typeof value === 'string' ? value.replace(/\{(\w+)\}/g, (token, name) => substitutions[name] ?? token) : value;
}
const localized = (message, values) => pandaDevice.language?.translate(message, values) ?? englishText(message, values);
const setText = (selector, value, values) => {
  if (pandaDevice.language) pandaDevice.language.setMessage($(selector), value, values);
  else $(selector).textContent = englishText(value, values);
};
let settingsToastTimer;
let settingsToastProgress;
function clearSettingsToast() {
  clearTimeout(settingsToastTimer);
  settingsToastProgress?.cancel();
  settingsToastProgress = null;
  $('#toast-countdown').hidden = true;
  $('#settings-toast').hidden = true;
  setText('#toast-message', '');
}
function showSettingsToast(message, kind = 'success', values) {
  clearSettingsToast();
  const toast = $('#settings-toast');
  toast.className = `alert alert-${kind}`;
  setText('#toast-message', message, values);
  toast.hidden = false;
  if (kind === 'success') {
    const duration = 5000;
    $('#toast-countdown').hidden = false;
    settingsToastProgress = $('#toast-countdown-fill').animate(
      [{strokeDashoffset: '100'}, {strokeDashoffset: '0'}], {duration, easing: 'linear', fill: 'forwards'});
    settingsToastTimer = setTimeout(clearSettingsToast, duration);
    if (toast.matches(':hover, :focus-within')) pauseSettingsToast();
  }
}

function pauseSettingsToast() {
  if (settingsToastProgress?.playState !== 'running') return;
  clearTimeout(settingsToastTimer);
  settingsToastProgress.pause();
}

function resumeSettingsToast() {
  if (settingsToastProgress?.playState !== 'paused' || $('#settings-toast').matches(':hover, :focus-within')) return;
  const remaining = settingsToastProgress.effect.getTiming().duration - (settingsToastProgress.currentTime || 0);
  settingsToastProgress.play();
  settingsToastTimer = setTimeout(clearSettingsToast, Math.max(0, remaining));
}

let installedVersion;
let latestRelease = null;
let githubRelease = null;
let selectedRelease = null;
let updateCheckStarted = false;
let updateCheckBusy = false;
let updateToastShown = false;

function parseVersion(value) {
  if (typeof value !== 'string') return null;
  const match = /^v?(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)(?:-([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?(?:\+[0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*)?$/.exec(value);
  if (!match) return null;
  if (match[4]?.split('.').some(part => /^0\d+$/.test(part))) return null;
  const numbers = match.slice(1, 4).map(Number);
  return numbers.every(Number.isSafeInteger) ? {numbers, prerelease: match[4] || ''} : null;
}

function isNewerVersion(candidate, installed) {
  const next = parseVersion(candidate);
  const current = parseVersion(installed);
  if (!next || !current || next.prerelease) return false;
  for (let index = 0; index < 3; index++) {
    if (next.numbers[index] !== current.numbers[index]) return next.numbers[index] > current.numbers[index];
  }
  return Boolean(current.prerelease);
}

function showAvailableUpdates() {
  const tag = parseVersion(latestRelease?.tag_name);
  const version = (githubRelease?.tag || (tag && latestRelease.tag_name) || '').replace(/^v/, '');
  const available = githubRelease ? !githubRelease.reinstall : tag && !latestRelease.draft && !latestRelease.prerelease &&
    isNewerVersion(version, installedVersion) && Array.isArray(latestRelease.assets) &&
    latestRelease.assets.some(asset => asset?.state === 'uploaded' && asset.size > 0 &&
      asset.name === pandaDevice.prefix + '-v' + version + '-ota.bin');
  const badge = $('#firmware-update');
  badge.hidden = !available;
  if (available) {
    badge.href = githubRelease ? '#firmware-form'
      : 'https://github.com/' + pandaDevice.repository + '/releases/tag/' + encodeURIComponent(latestRelease.tag_name);
    badge.target = githubRelease ? '_self' : '_blank';
    if (pandaDevice.language) pandaDevice.language.setAttribute(badge, 'title', 'Firmware v{version} is available', {version});
    else badge.title = `Firmware v${version} is available`;
    setText('#updates-toast-message', 'Update available: firmware v{version}.', {version});
    $('#updates-toast-link').href = badge.href;
    $('#updates-toast-link').target = badge.target;
    if (!updateToastShown) {
      $('#updates-toast').hidden = false;
      updateToastShown = true;
    }
  } else $('#updates-toast').hidden = true;
}

async function checkBrowserRelease() {
  const controller = new AbortController();
  const timeout = setTimeout(() => controller.abort(), 8000);
  try {
    const response = await fetch('https://api.github.com/repos/' + pandaDevice.repository + '/releases/latest', {
      headers: {Accept: 'application/vnd.github+json'}, credentials: 'omit', referrerPolicy: 'no-referrer',
      cache: 'no-store', signal: controller.signal
    });
    if (!response.ok) return;
    latestRelease = await response.json();
    showAvailableUpdates();
  } catch {
    // Offline, timeouts and GitHub rate limits leave update indicators hidden until the next page load.
  } finally {
    clearTimeout(timeout);
  }
}

const githubUpdatePath = '/api/v1/update/github';
async function getGithubUpdate(force = false) {
  const options = {cache: 'no-store', signal: AbortSignal.timeout(8000)};
  const response = force
    ? await fetch(githubUpdatePath + '/check', {...options, method: 'POST', headers: {'Content-Type': 'application/json'}})
    : await fetch(githubUpdatePath, options);
  if (response.status === 404) return null;
  if (!response.ok) throw new Error('Could not check GitHub for firmware.');
  return response.json();
}

async function waitForGithubUpdate(result, active, timeout) {
  const deadline = Date.now() + timeout;
  while (result?.state === active && Date.now() < deadline) {
    await new Promise(resolve => setTimeout(resolve, 1000));
    result = await getGithubUpdate();
  }
  return result;
}

function renderGithubUpdate(result) {
  githubRelease = result.tag ? result : null;
  const status = {
    checking: 'Checking GitHub for firmware…',
    current: 'The firmware is up to date.',
    no_release: 'No stable GitHub release found.',
    no_asset: 'The GitHub release has no compatible OTA firmware.',
    check_failed: 'Could not check GitHub for firmware.',
    installing: 'Downloading and installing firmware from GitHub…',
    staged: 'Firmware installed. Restart the device to apply it.'
  };
  const message = githubRelease
    ? (githubRelease.reinstall ? 'Firmware v{version} is already installed.' : 'Firmware v{version} is available')
    : status[result.state];
  setText('#github-update-status', message || '', {version: githubRelease?.tag.replace(/^v/, '')});
  $('#github-update-status').hidden = !message;
  $('#github-update-actions').hidden = result.state === 'disabled';
  $('#github-update-check').disabled = ['checking', 'installing', 'staged'].includes(result.state);
  $('#github-update').hidden = !githubRelease;
  $('#firmware-upload').disabled = updateBusy || result.state === 'installing' || result.state === 'staged';
  if (githubRelease) {
    $('#github-update').className = githubRelease.reinstall ? '' : 'primary-button';
    setText('#github-update', githubRelease.reinstall ? 'Reinstall' : 'Update');
  }
  showAvailableUpdates();
}

async function checkForUpdates(force = false) {
  if (updateBusy || updateCheckBusy || (!force && updateCheckStarted)) return;
  updateCheckStarted = true;
  updateCheckBusy = true;
  try {
    if (force) {
      latestRelease = null;
      renderGithubUpdate({state: 'checking'});
    }
    const result = await getGithubUpdate(force);
    if (!result && !force) {
      await checkBrowserRelease();
      return;
    }
    if (!result) throw new Error('Could not check GitHub for firmware.');
    renderGithubUpdate(result);
    if (result.state === 'checking') {
      const checked = await waitForGithubUpdate(result, 'checking', 30000);
      renderGithubUpdate(checked?.state === 'checking' || !checked ? {state: 'check_failed'} : checked);
    } else if (result.state === 'installing') {
      renderGithubUpdate(await waitForGithubUpdate(result, 'installing', 150000) || {state: 'check_failed'});
    }
  } catch {
    renderGithubUpdate({state: 'check_failed'});
  } finally {
    updateCheckBusy = false;
  }
}

function showReleasePreview(event) {
  if (!githubRelease || updateBusy) return;
  event?.preventDefault();
  selectedRelease = githubRelease;
  setText('#release-title', 'Firmware {tag}', {tag: selectedRelease.tag});
  $('#release-no-notes').hidden = renderPandaReleaseNotes($('#release-notes'), selectedRelease.notes);
  setText('#release-install', selectedRelease.reinstall ? 'Reinstall' : 'Update');
  $('#release-dialog').showModal();
}

function showDeviceStatus(state) {
  const network = state.network || {};
  const hostname = network.hostname ? `${network.hostname}.local` : '';
  setText('#network-mode', network.mode === 'ap' ? 'Setup access point' : network.connected ? 'Connected' : 'Disconnected');
  $('#network-ssid').textContent = network.ssid || '—';
  const signal = network.rssi >= -50 ? 'Excellent' : network.rssi >= -60 ? 'Good'
    : network.rssi >= -70 ? 'Fair' : network.rssi >= -80 ? 'Weak' : 'Very weak';
  setText('#network-rssi', network.connected && Number.isFinite(network.rssi) ? '{signal} ({rssi} dBm)' : '—',
    translate => ({signal: translate(signal), rssi: network.rssi}));
  setText('#network-hostname', hostname || '—');
  setText('#network-ip', network.ip || '—');
  setText('#network-mac', network.mac || '—');
  setText('#status-firmware-version', state.firmware_version || 'unknown');
  installedVersion = state.firmware_version;
  showAvailableUpdates();
  const uptime = Number.isFinite(state.uptime) && state.uptime >= 0 ? Math.floor(state.uptime) : null;
  setText('#device-uptime', uptime === null ? '—' : `${Math.floor(uptime / 3600)}h ${Math.floor(uptime / 60) % 60}m ${uptime % 60}s`);
  const usingIp = /^(?:\d{1,3}\.){3}\d{1,3}$/.test(location.hostname) || location.hostname.includes(':');
  const showMdns = network.connected === true && network.mdns_available === true && hostname && usingIp;
  $('#mdns-notice').hidden = !showMdns;
  if (showMdns) {
    $('#mdns-link').textContent = hostname;
    $('#mdns-link').href = `http://${hostname}/`;
  }
}
function showMqttStatus(mqtt = {}) {
  const connected = mqtt.connected === true;
  $('#mqtt-status-message').hidden = connected;
  setText('#mqtt-status-message', 'Not configured yet');
  $('#mqtt-status-details').hidden = !connected;
  setText('#mqtt-status-connection', connected ? 'Connected' : '—');
  setText('#mqtt-status-broker', connected ? `${mqtt.host}:${mqtt.port}` : '—');
  setText('#mqtt-status-state-topic', connected ? mqtt.state_topic || '—' : '—');
  setText('#mqtt-status-availability-topic', connected ? mqtt.availability_topic || '—' : '—');
}

async function loadWifiSettings() {
  try {
    const response = await fetch('/api/v1/settings/wifi', {cache: 'no-store'});
    if (!response.ok) throw new Error('Could not load Wi-Fi settings.');
    const settings = await response.json();
    $('#wifi-ssid').value = settings.ssid || '';
    setText('#wifi-password-note', settings.password_configured
      ? 'A password is saved but never shown. Enter it again to replace it, or leave blank for an open network.'
      : 'Leave the password blank to connect to an open network.');
  } catch (error) {
    if (location.protocol !== 'file:') showSettingsToast(error.message, 'error');
  }
}

async function saveWifiSettings(event) {
  event.preventDefault();
  const button = $('#wifi-save');
  button.disabled = true;
  clearSettingsToast();
  try {
    const response = await fetch('/api/v1/settings/wifi', {
      method: 'POST',
      headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({ssid: $('#wifi-ssid').value, password: $('#wifi-password').value})
    });
    const result = await response.json().catch(() => ({}));
    if (!response.ok) throw new Error(result.error === 'invalid_wifi_settings'
      ? 'Enter an SSID and a password with at least 8 characters, or leave it blank for an open network.'
      : 'Could not save Wi-Fi settings.');
    showSettingsToast('Settings saved. The device is rebooting; reconnect using the new network details.');
  } catch (error) {
    showSettingsToast(error.message, 'error');
    button.disabled = false;
  }
}

async function loadMqttSettings() {
  try {
    const response = await fetch('/api/v1/settings/mqtt', {cache: 'no-store'});
    if (!response.ok) throw new Error('Could not load MQTT settings.');
    const settings = await response.json();
    $('#mqtt-enabled').checked = settings.enabled === true;
    setMqttFieldsVisible(settings.enabled === true);
    $('#mqtt-host').value = settings.host || '';
    $('#mqtt-port').value = settings.port || 1883;
    $('#mqtt-username').value = settings.username || '';
  } catch (error) {
    if (location.protocol !== 'file:') showSettingsToast(error.message, 'error');
  }
}

function setMqttFieldsVisible(visible) {
  $('#mqtt-fields').hidden = !visible;
  $('#mqtt-fields').querySelectorAll('input').forEach(input => { input.disabled = !visible; });
}

async function saveMqttSettings(event) {
  event.preventDefault();
  const button = $('#mqtt-save');
  button.disabled = true;
  clearSettingsToast();
  try {
    const response = await fetch('/api/v1/settings/mqtt', {
      method: 'POST', headers: {'Content-Type': 'application/json'},
      body: JSON.stringify({
        enabled: $('#mqtt-enabled').checked,
        host: $('#mqtt-host').value,
        port: Number($('#mqtt-port').value),
        username: $('#mqtt-username').value,
        password: $('#mqtt-password').value
      })
    });
    const result = await response.json().catch(() => ({}));
    if (!response.ok) throw new Error(result.error === 'invalid_mqtt_settings'
      ? 'Enter a broker host when MQTT is enabled and a valid port from 1 to 65535.'
      : 'Could not save MQTT settings.');
    $('#mqtt-password').value = '';
    showSettingsToast('Settings saved. The broker connection is restarting.');
    await loadMqttSettings();
  } catch (error) {
    showSettingsToast(error.message, 'error');
  } finally {
    button.disabled = false;
  }
}

function reloadCountdown(selector, message) {
  let seconds = 5;
  const countdown = () => {
    setText(selector, seconds === 1 ? '{message} This page will reload in {seconds} second.'
      : '{message} This page will reload in {seconds} seconds.', translate => ({message: translate(message), seconds}));
    if (seconds === 0) {
      location.reload();
      return;
    }
    seconds--;
    setTimeout(countdown, 1000);
  };
  countdown();
}

let updateBusy = false;
async function uploadFirmware(event) {
  event.preventDefault();
  const file = $('#firmware-file').files[0];
  if (!file || updateBusy) return;
  updateBusy = true;
  $('#firmware-upload').disabled = true;
  $('#update-close').hidden = true;
  $('#upload-progress').value = 0;
  $('#install-progress').value = 0;
  setText('#transfer-label', 'Upload');
  setText('#upload-percent', '0%');
  setText('#install-status', 'Waiting');
  setText('#update-title', 'Updating firmware and web UI');
  $('#update-message').className = '';
  setText('#update-message', 'Uploading image. Keep the device powered.');
  $('#update-dialog').showModal();
  try {
    await new Promise((resolve, reject) => {
      const request = new XMLHttpRequest();
      request.open('POST', '/api/v1/update/firmware');
      request.setRequestHeader('Content-Type', 'application/octet-stream');
      request.responseType = 'json';
      request.timeout = 120000;
      request.upload.onprogress = progress => {
        if (!progress.lengthComputable || progress.total === 0) return;
        const percent = Math.min(100, Math.round(progress.loaded / progress.total * 100));
        $('#upload-progress').value = percent;
        setText('#upload-percent', `${percent}%`);
        // The board writes flash while receiving; it supplies no installation percentage.
        $('#install-progress').removeAttribute('value');
        setText('#install-status', 'In progress…');
      };
      request.upload.onload = () => {
        $('#upload-progress').value = 100;
        setText('#upload-percent', '100%');
        $('#install-progress').removeAttribute('value');
        setText('#install-status', 'Verifying…');
        setText('#update-message', 'Upload complete. Finishing installation and verifying the image…');
      };
      request.onload = () => {
        const result = request.response || {};
        if (request.status >= 200 && request.status < 300 && result.installed === true && result.rebooting === true) {
          resolve();
          return;
        }
        const errors = {
          [pandaDevice.wrongProject]: pandaDevice.wrongProjectMessage,
          update_in_progress: 'A firmware installation is already in progress.',
          invalid_firmware_image: 'The firmware image is invalid or incomplete.',
          invalid_firmware_size: 'The firmware file is too small or too large.',
          reboot_schedule_failed: 'The image was installed, but automatic reboot failed. Restart the device manually.'
        };
        reject(new Error(errors[result.error] || 'Update failed. Check the image and try again.'));
      };
      request.onerror = () => reject(new Error('Connection lost during the update. Check the device before retrying.'));
      request.ontimeout = () => reject(new Error('The update timed out. Check the device before retrying.'));
      request.send(file);
    });
    $('#upload-progress').value = 100;
    setText('#upload-percent', '100%');
    $('#install-progress').value = 100;
    setText('#install-status', 'Complete');
    reloadCountdown('#update-message', 'Update installed successfully. The device will reboot.');
  } catch (error) {
    updateBusy = false;
    $('#install-progress').value = 0;
    setText('#install-status', 'Not completed');
    $('#update-message').className = 'error';
    setText('#update-message', error.message);
    $('#update-close').hidden = false;
    $('#firmware-upload').disabled = false;
  }
}

async function installGithubRelease() {
  if (!selectedRelease || updateBusy) return;
  const tag = selectedRelease.tag;
  $('#release-dialog').close();
  updateBusy = true;
  $('#firmware-upload').disabled = true;
  $('#update-close').hidden = true;
  $('#upload-progress').removeAttribute('value');
  $('#install-progress').removeAttribute('value');
  setText('#upload-percent', '');
  setText('#transfer-label', 'Download');
  setText('#install-status', 'In progress…');
  setText('#update-title', 'Updating firmware and web UI');
  $('#update-message').className = '';
  setText('#update-message', 'Downloading and installing firmware from GitHub…');
  $('#update-dialog').showModal();
  let staged = false;
  try {
    const response = await fetch(githubUpdatePath, {
      method: 'POST', headers: {'Content-Type': 'application/octet-stream'}, body: tag,
      signal: AbortSignal.timeout(8000)
    });
    if (!response.ok) throw new Error('Could not start the GitHub installation. Check the release and try again.');
    const result = await waitForGithubUpdate(await response.json(), 'installing', 150000);
    if (result) renderGithubUpdate(result);
    if (result?.state !== 'staged') throw new Error(result?.state === 'install_failed'
      ? 'Could not install the GitHub firmware. Try again.'
      : 'The update timed out. Check the device before retrying.');
    staged = true;
    $('#upload-progress').value = 100;
    setText('#upload-percent', '100%');
    $('#install-progress').value = 100;
    setText('#install-status', 'Complete');
    try {
      const restart = await fetch('/api/v1/device/restart', {method: 'POST', signal: AbortSignal.timeout(8000)});
      if (!restart.ok) throw new Error();
    } catch {
      throw new Error('The image was installed, but automatic reboot failed. Restart the device manually.');
    }
    reloadCountdown('#update-message', 'Update installed successfully. The device will reboot.');
  } catch (error) {
    updateBusy = false;
    $('#firmware-upload').disabled = staged;
    $('#update-close').hidden = false;
    $('#update-message').className = 'error';
    setText('#update-message', error.message);
    if (!staged) {
      $('#upload-progress').value = 0;
      $('#install-progress').value = 0;
      setText('#install-status', 'Not completed');
    }
  }
}

async function restartDevice() {
  const button = $('#restart-device');
  if (button.disabled) return;
  button.disabled = true;
  setText('#restart-title', 'Restarting device');
  $('#restart-message').className = '';
  $('#restart-close').hidden = true;
  setText('#restart-message', 'Restarting device...');
  $('#restart-dialog').showModal();
  try {
    const response = await fetch('/api/v1/device/restart', {method: 'POST'});
    const result = await response.json();
    if (!response.ok || result.rebooting !== true) throw new Error('Could not restart device. Please try again.');
    reloadCountdown('#restart-message', 'The device is restarting.');
  } catch (error) {
    setText('#restart-title', 'Restart failed');
    $('#restart-message').className = 'error';
    setText('#restart-message', error.message);
    $('#restart-close').hidden = false;
    button.disabled = false;
  }
}

async function resetDevice() {
  setText('#reset-message', 'Erasing settings and rebooting…');
  $('#reset-open').disabled = true;
  try {
    const response = await fetch('/api/v1/device/reset', {method: 'POST'});
    if (!response.ok) throw new Error('Could not reset device.');
    setText('#reset-message', 'Settings erased. The device is rebooting into setup mode.');
  } catch (error) {
    setText('#reset-message', error.message);
    $('#reset-open').disabled = false;
  }
}

function formatBytes(value) {
  if (!Number.isFinite(value) || value < 0) return '—';
  const unit = value >= 1048576 ? 'MiB' : 'KiB';
  return `${(value / (unit === 'MiB' ? 1048576 : 1024)).toFixed(1)} ${unit}`;
}

function showSystemInfo(info) {
  $('#info-revision').textContent = info.pcb_revision || '—';
  $('#info-serial').textContent = info.pcb_serial || '—';
  setText('#info-cpu', Number.isFinite(info.cpu_mhz) ? `${info.cpu_mhz} MHz` : '—');
  setText('#info-flash', formatBytes(info.flash_bytes));
  const resets = ['Unknown', 'Power on', 'External reset', 'Software restart', 'Panic / exception',
    'Interrupt watchdog', 'Task watchdog', 'Other watchdog', 'Deep sleep wake', 'Brownout',
    'SDIO reset', 'USB reset', 'JTAG reset', 'eFuse error', 'Power glitch', 'CPU lockup'];
  setText('#info-reset', resets[info.reset_reason] || 'Unknown');
  setText('#info-heap-free', formatBytes(info.heap_free_bytes));
  setText('#info-heap-min', formatBytes(info.heap_min_free_bytes));
}

let infoBusy = false;
async function loadInfo() {
  if (infoBusy || updateBusy || document.hidden || $('#info-page').hidden) return;
  infoBusy = true;
  $('#info-refresh').disabled = true;
  $('#info-status').hidden = true;
  setText('#info-status', '');
  try {
    const [infoResponse, stateResponse] = await Promise.all([
      fetch('/api/v1/info', {cache: 'no-store'}), fetch('/api/v1/state', {cache: 'no-store'})
    ]);
    if (!infoResponse.ok || !stateResponse.ok) throw new Error('Information unavailable');
    const [info, state] = await Promise.all([infoResponse.json(), stateResponse.json()]);
    showSystemInfo(info);
    showDeviceStatus(state);
    showMqttStatus(state.mqtt);
  } catch {
    setText('#info-status', 'Device information unavailable. Try Refresh.');
    $('#info-status').hidden = false;
  } finally {
    infoBusy = false;
    $('#info-refresh').disabled = false;
  }
}

let logCursor = '0';
let logBoot = '';
let logsPaused = false;
let logRequest;
let logTimer;
let logStatus;

function logsActive() {
  return location.hash === '#logs' && !document.hidden && !logsPaused && !updateBusy;
}

function scrollLogs() {
  if ($('#logs-autoscroll').checked) $('#logs-output').scrollTop = $('#logs-output').scrollHeight;
}

function setLogStatus(label, live = false) {
  if (logStatus !== label) setText('#logs-status-label', label);
  logStatus = label;
  $('#logs-status').setAttribute('data-live', String(live));
}

async function refreshLogs() {
  if (!logsActive() || logRequest) return;
  clearTimeout(logTimer);
  const controller = new AbortController();
  logRequest = controller;
  const timeout = setTimeout(() => controller.abort(), 5000);
  try {
    const query = logBoot ? `?since=${logCursor}&boot=${logBoot}` : '';
    const response = await fetch(`/api/v1/logs${query}`, {cache: 'no-store', signal: controller.signal});
    if (!response.ok) throw new Error('Logs unavailable');
    const cursor = response.headers.get('X-Log-Cursor');
    const boot = response.headers.get('X-Log-Boot');
    if (!/^\d{1,20}$/.test(cursor || '') || !/^\d{1,10}$/.test(boot || '')) throw new Error('Invalid log response');
    const text = await response.text();
    if (controller.signal.aborted || !logsActive()) return;
    const output = $('#logs-output');
    if (logBoot && boot !== logBoot) output.textContent = localized('[Device restarted; previous logs cleared.]') + '\n';
    const gap = response.headers.get('X-Log-Dropped') === '1' ? '\n' + localized('[Earlier log output was overwritten.]') + '\n' : '';
    // Bound browser memory too; render device text without interpreting HTML or terminal colours.
    output.textContent = (output.textContent + gap + text.replace(/\x1b\[[0-?]*[ -/]*[@-~]/g, '')).slice(-32768);
    logCursor = cursor;
    logBoot = boot;
    setLogStatus('Live', true);
    scrollLogs();
  } catch (error) {
    if (logsActive()) setLogStatus('Retrying');
  } finally {
    clearTimeout(timeout);
    logRequest = null;
    if (logsActive()) logTimer = setTimeout(refreshLogs, 2000);
  }
}

function syncLogPolling() {
  clearTimeout(logTimer);
  if (logsActive()) {
    setLogStatus('Connecting');
    refreshLogs();
  } else {
    logRequest?.abort();
    setLogStatus(logsPaused ? 'Paused' : 'Inactive');
  }
}

function toggleLogsPaused() {
  logsPaused = !logsPaused;
  setText('#logs-pause', logsPaused ? 'Resume' : 'Pause');
  $('#logs-pause').setAttribute('aria-pressed', String(logsPaused));
  syncLogPolling();
}

function downloadLogs() {
  const url = URL.createObjectURL(new Blob([$('#logs-output').textContent], {type: 'text/plain;charset=utf-8'}));
  const link = document.createElement('a');
  link.href = url;
  link.download = pandaDevice.prefix + '-logs.txt';
  link.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

async function transferBackup(restore, onRestore) {
  const token = $('#backup-token').value.trim();
  const file = $('#backup-file').files[0];
  if (!/^[a-f0-9]{32}$/.test(token)) return showSettingsToast('Enter the current USB token.', 'error');
  if (restore && (!file || file.size > 512)) return showSettingsToast('Choose a valid settings file.', 'error');
  if (restore && !confirm(localized('Replace the saved device settings?'))) return;
  const request = async (path, method, body) => {
    const response = await fetch('/api/v1/' + path, {
      method, body, cache: 'no-store', redirect: 'error',
      headers: {Authorization: 'Bearer ' + token, 'Content-Type': 'application/json'}
    });
    if (response.status === 401) throw new Error('Enter the current USB token.');
    if (!response.ok) throw new Error('Settings transfer failed.');
    return response;
  };
  $('#backup-download').disabled = $('#backup-restore').disabled = true;
  try {
    if (restore) {
      await request('restore', 'POST', file);
      $('#backup-file').value = '';
      await onRestore();
      showSettingsToast('Settings restored. Restart the device to apply them.');
    } else {
      await request('backup', 'POST');
      const response = await request('backup', 'GET');
      const link = document.createElement('a');
      const url = URL.createObjectURL(await response.blob());
      link.href = url;
      link.download = pandaDevice.prefix + '-settings.json';
      link.click();
      setTimeout(() => URL.revokeObjectURL(url), 1000);
    }
  } catch (error) {
    showSettingsToast(error.message, 'error');
  } finally {
    $('#backup-token').value = '';
    $('#backup-download').disabled = $('#backup-restore').disabled = false;
  }
}

function bindDeviceServices(onRestore) {
  $('#backup-download').addEventListener('click', () => transferBackup(false));
  $('#backup-restore').addEventListener('click', () => transferBackup(true, onRestore));
  $('#info-refresh').addEventListener('click', loadInfo);
  $('#logs-pause').addEventListener('click', toggleLogsPaused);
  $('#logs-autoscroll').addEventListener('change', scrollLogs);
  $('#logs-download').addEventListener('click', downloadLogs);
  document.addEventListener('visibilitychange', syncLogPolling);
  $('#toast-close').addEventListener('click', clearSettingsToast);
  $('#updates-toast-close').addEventListener('click', () => { $('#updates-toast').hidden = true; });
  $('#settings-toast').addEventListener('mouseenter', pauseSettingsToast);
  $('#settings-toast').addEventListener('mouseleave', resumeSettingsToast);
  $('#settings-toast').addEventListener('focusin', pauseSettingsToast);
  $('#settings-toast').addEventListener('focusout', resumeSettingsToast);
  $('#mdns-close').addEventListener('click', () => { $('#mdns-notice').hidden = true; });
  $('#wifi-form').addEventListener('submit', saveWifiSettings);
  $('#mqtt-form').addEventListener('submit', saveMqttSettings);
  $('#mqtt-enabled').addEventListener('change', () => setMqttFieldsVisible($('#mqtt-enabled').checked));
  $('#firmware-form').addEventListener('submit', uploadFirmware);
  $('#github-update').addEventListener('click', showReleasePreview);
  $('#github-update-check').addEventListener('click', () => checkForUpdates(true));
  $('#firmware-update').addEventListener('click', showReleasePreview);
  $('#updates-toast-link').addEventListener('click', showReleasePreview);
  $('#release-install').addEventListener('click', installGithubRelease);
  $('#update-close').addEventListener('click', () => $('#update-dialog').close());
  $('#update-dialog').addEventListener('cancel', event => { if (updateBusy) event.preventDefault(); });
  $('#reset-open').addEventListener('click', () => $('#reset-dialog').showModal());
  $('#restart-device').addEventListener('click', restartDevice);
  $('#restart-close').addEventListener('click', () => $('#restart-dialog').close());
  $('#restart-dialog').addEventListener('cancel', event => { if ($('#restart-device').disabled) event.preventDefault(); });
  $('#reset-dialog').addEventListener('close', () => {
    if ($('#reset-dialog').returnValue === 'reset') resetDevice();
  });
}
