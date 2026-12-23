"use strict";

const byId = id => document.getElementById(id);
const {ready: languageReady, translate, setMessage: bindMessage} = createPandaCoreI18n(byId("language"), async code => {
    const response = await fetch(`/i18n/${code}.json`);
    return response.ok ? response.json() : null;
});
const setMessage = (element, key, values) => bindMessage(element, key || "", values, "");
let token = "";
let busy = false;
let release = null;
let selectedRelease = null;
let releaseState = "";
let openedTag = "";
let releaseTimer;

async function request(path, options = {}) {
    const headers = new Headers(options.headers);
    headers.set("Authorization", "Bearer " + token);
    const response = await fetch(path, { ...options, headers, cache: "no-store" });
    if (response.status === 403) {
        token = "";
        byId("console").hidden = true;
        byId("release-dialog").close();
        clearTimeout(releaseTimer);
        throw new Error("accessDenied");
    }
    if (!response.ok) throw new Error("requestFailed", { cause: await response.text() });
    return response;
}

function showError(element, error) {
    if (error.message === "accessDenied") setMessage(element, "accessDenied");
    else if (error.cause) setMessage(element, "requestFailedWithDetail", { detail: error.cause });
    else setMessage(element, "requestFailed");
}

async function action(work) {
    if (busy) return;
    busy = true;
    const buttons = Array.from(document.querySelectorAll("button"));
    buttons.forEach(button => button.disabled = true);
    try {
        await languageReady;
        setMessage(byId("status"), "working");
        setMessage(byId("status"), await work());
    } catch (error) {
        showError(byId("status"), error);
    } finally {
        busy = false;
        buttons.forEach(button => button.disabled = false);
        syncUpdateControls();
    }
}

async function diagnostics() {
    const info = await (await request("/api/info")).json();
    byId("info").replaceChildren();
    for (const [label, value] of [
        ["target", info.target], ["espIdf", info.idf_version],
        ["uptime", Math.floor(info.uptime_us / 1000000) + " s"],
        ["freeHeap", info.free_heap + " B"]
    ]) {
        const name = document.createElement("dt");
        const content = document.createElement("dd");
        setMessage(name, label);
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
        clearTimeout(releaseTimer);
        await refreshRelease();
        return "connected";
    });
});
byId("refresh").addEventListener("click", () => action(diagnostics));
byId("save").addEventListener("click", () => action(async () => {
    await request("/api/settings", {
        method: "POST",
        body: new Uint8Array([byId("report").checked ? 1 : 0]),
        headers: { "Content-Type": "application/octet-stream" }
    });
    return "settingsSaved";
}));

function showChangelog() {
    if (!release || byId("release-dialog").open) return;
    selectedRelease = release;
    openedTag = release.tag;
    setMessage(byId("release-title"), "releaseTitle", { tag: release.tag });
    byId("release-no-notes").hidden = renderPandaReleaseNotes(byId("release-notes"), release.notes);
    byId("release-dialog").showModal();
}

function renderRelease(result) {
    releaseState = result.state;
    release = result.tag ? result : null;
    const messages = {
        checking: "releaseChecking",
        current: "releaseCurrent",
        no_release: "releaseMissing",
        no_asset: "releaseAssetMissing",
        check_failed: "releaseCheckFailed",
        installing: "releaseInstalling",
        install_failed: "releaseInstallFailed",
        staged: "releaseStaged"
    };
    const message = messages[result.state] || (release ? (release.reinstall ? "releaseCurrent" : "releaseAvailable") : "");
    setMessage(byId("release-status"), message, { tag: result.tag });
    byId("release-status").hidden = !message;
    byId("update-notice").hidden = !release || release.reinstall;
    byId("release-actions").hidden = !release;
    syncUpdateControls();
    if (release) {
        const label = release.reinstall ? "reinstall" : "updateNow";
        setMessage(byId("update-now"), label);
        setMessage(byId("dialog-update"), label);
        setMessage(byId("update-link"), "releaseAvailableLink", { tag: release.tag });
        if (!release.reinstall && location.hash === "#update" && openedTag !== release.tag) showChangelog();
    } else {
        byId("release-dialog").close();
    }
}

function syncUpdateControls() {
    byId("restart").disabled = busy || releaseState === "installing";
    byId("firmware-file").disabled = byId("stage-update").disabled =
        busy || releaseState === "installing" || releaseState === "staged";
}

async function refreshRelease() {
    let delay = 30000;
    try {
        const result = await (await request("/api/ota/github")).json();
        renderRelease(result);
        if (result.state === "disabled") return;
        if (result.state === "checking" || result.state === "installing") delay = 1000;
    } catch (error) {
        if (!token) throw error;
        if (!byId("release-status").hidden) showError(byId("release-status"), error);
    }
    if (token) releaseTimer = setTimeout(() => refreshRelease().catch(() => {}), delay);
}

byId("update-link").addEventListener("click", event => {
    event.preventDefault();
    location.hash = "update";
    byId("update").scrollIntoView();
    showChangelog();
});
byId("changelog").addEventListener("click", showChangelog);
window.addEventListener("hashchange", () => {
    if (location.hash === "#update" && release && !release.reinstall && openedTag !== release.tag) showChangelog();
});

function installRelease() {
    if (!selectedRelease) return;
    action(async () => {
        const tag = selectedRelease.tag;
        byId("release-dialog").close();
        await request("/api/ota/github", { method: "POST", body: tag });
        clearTimeout(releaseTimer);
        renderRelease({ state: "installing" });
        await refreshRelease();
    });
}

byId("update-now").addEventListener("click", showChangelog);
byId("dialog-update").addEventListener("click", installRelease);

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

upload("backup", "/api/settings", "settingsRestored");
upload("firmware", "/api/ota", "releaseStaged");
byId("restart").addEventListener("click", () => {
    if (window.confirm(translate("confirmRestart", {}, "Restart the device?"))) action(async () => {
        await request("/api/restart", { method: "POST" });
        return "restartRequested";
    });
});
