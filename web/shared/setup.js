"use strict";

function bindPandaSetup(language) {
  const $ = selector => document.querySelector(selector);
  function setMessage(element, message, values) {
    if (language) language.setMessage(element, message, values);
    else element.textContent = message;
  }
  const form = $('form'), scan = $('#scan'), list = $('#networks'), statusText = $('#status');
  const ssid = $('#ssid'), password = $('#password');
  scan.onclick = async () => {
    scan.disabled = true;
    $('button[type=submit]').disabled = true;
    list.replaceChildren();
    setMessage(statusText, 'Scanning…');
    try {
      const response = await fetch('/api/v1/settings/wifi/scan', {cache: 'no-store'});
      if (!response.ok) throw new Error();
      const seen = new Set();
      for (const net of await response.json()) {
        if (seen.has(net.ssid)) continue;
        seen.add(net.ssid);
        const button = document.createElement('button'), signal = document.createElement('small');
        button.type = 'button';
        button.textContent = net.ssid;
        if (language) {
          setMessage(signal, net.locked ? 'Secured · {rssi} dBm' : 'Open · {rssi} dBm', {rssi: net.rssi});
        } else signal.textContent = `${net.locked ? 'Secured' : 'Open'} · ${net.rssi} dBm`;
        button.append(signal);
        button.onclick = () => {
          ssid.value = net.ssid;
          password.value = '';
          password.required = net.locked;
          password.focus();
        };
        list.append(button);
      }
      setMessage(statusText, seen.size ? '' : 'No networks found. Enter the name manually.');
    } catch {
      setMessage(statusText, 'Scan unavailable. Try again or enter the name manually.');
    } finally {
      scan.disabled = false;
      $('button[type=submit]').disabled = false;
    }
  };
  ssid.oninput = () => { password.required = false; };
  form.onsubmit = async event => {
    event.preventDefault();
    if (scan.disabled) return;
    for (const field of form.elements) field.disabled = true;
    setMessage(statusText, 'Connecting to Wi-Fi…');
    try {
      const response = await fetch('/api/v1/settings/wifi', {
        method: 'POST', headers: {'Content-Type': 'application/json'},
        body: JSON.stringify({ssid: ssid.value, password: password.value})
      });
      const result = await response.json();
      if (!response.ok || !result.saved || !result.rebooting) throw new Error();
      password.value = '';
      form.hidden = true;
      setMessage(statusText, '');
      $('#done').hidden = false;
    } catch {
      setMessage(statusText, 'Could not connect. Check the network name and password and try again.');
      for (const field of form.elements) field.disabled = false;
    }
  };
}
