"use strict";

const byId = id => document.getElementById(id);
let token = "";
let busy = false;

async function request(path, options = {}) {
    const headers = new Headers(options.headers);
    headers.set("Authorization", "Bearer " + token);
    const response = await fetch(path, { ...options, headers, cache: "no-store" });
    if (response.status === 403) {
        token = "";
        byId("console").hidden = true;
        throw new Error("Access denied. Enter a current token.");
    }
    if (!response.ok) throw new Error(await response.text() || "Request failed");
    return response;
}

async function action(work) {
    if (busy) return;
    busy = true;
    const buttons = Array.from(document.querySelectorAll("button"));
    buttons.forEach(button => button.disabled = true);
    byId("status").textContent = "Working…";
    try {
        byId("status").textContent = await work() || "";
    } catch (error) {
        byId("status").textContent = error.message;
    } finally {
        busy = false;
        buttons.forEach(button => button.disabled = false);
    }
}

async function diagnostics() {
    const info = await (await request("/api/info")).json();
    byId("info").replaceChildren();
    for (const [label, value] of [
        ["Target", info.target], ["ESP-IDF", info.idf_version],
        ["Uptime", Math.floor(info.uptime_us / 1000000) + " s"],
        ["Free heap", info.free_heap + " B"]
    ]) {
        const name = document.createElement("dt");
        const content = document.createElement("dd");
        name.textContent = label;
        content.textContent = value;
        byId("info").append(name, content);
    }
    byId("log").textContent = await (await request("/api/logs")).text();
    const stored = await (await request("/api/settings")).arrayBuffer();
    byId("report").checked = new Uint8Array(stored)[0] === 1;
    byId("console").hidden = false;
}

byId("access").addEventListener("submit", event => {
    event.preventDefault();
    action(async () => {
        token = event.target.elements.token.value.trim();
        event.target.reset();
        await diagnostics();
        return "Connected";
    });
});
byId("refresh").addEventListener("click", () => action(diagnostics));
byId("save").addEventListener("click", () => action(async () => {
    await request("/api/settings", {
        method: "POST",
        body: new Uint8Array([byId("report").checked ? 1 : 0]),
        headers: { "Content-Type": "application/octet-stream" }
    });
    return "Settings saved";
}));
byId("release").addEventListener("submit", event => {
    event.preventDefault();
    action(async () => {
        const query = new URLSearchParams({ version: event.target.elements.version.value.trim() });
        const result = await (await request("/api/release?" + query)).json();
        return result.newer ? "The offered release is newer." : "No newer stable version found.";
    });
});

byId("download").addEventListener("click", () => action(async () => {
    const url = URL.createObjectURL(await (await request("/api/settings")).blob());
    const link = document.createElement("a");
    link.href = url;
    link.download = "settings.bin";
    link.click();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
}));

function upload(form, path, message) {
    byId(form).addEventListener("submit", event => {
        event.preventDefault();
        action(async () => {
            const file = event.target.elements.file.files[0];
            await request(path, { method: "POST", body: file, headers: { "Content-Type": "application/octet-stream" } });
            event.target.reset();
            return message;
        });
    });
}

upload("backup", "/api/settings", "Settings restored");
upload("firmware", "/api/ota", "Update staged. Restart to apply.");
byId("restart").addEventListener("click", () => {
    if (window.confirm("Restart the device?")) action(async () => {
        await request("/api/restart", { method: "POST" });
        return "Restart requested. Reconnect after the device starts.";
    });
});
