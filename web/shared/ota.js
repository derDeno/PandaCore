"use strict";

globalThis.PandaOta = (() => {
    const stylesheet = new URL("ota.css", document.currentScript.src).href;
    const english = {
        "ota-github": "Firmware Update",
        "ota-current": "Current version",
        "ota-latest": "Latest on GitHub",
        "ota-refresh": "Check for updates",
        "ota-github-checking": "Checking GitHub…",
        "ota-github-unavailable": "No compatible update available.",
        "ota-github-check-failed": "Could not check GitHub for updates.",
        "alert-fw-update-text": "A new firmware version is available.",
        "ota-github-reinstall": "Reinstall",
        "ota-notes": "Release notes",
        "ota-no-notes": "No release notes were provided.",
        "btn-cancel": "Cancel",
        "btn-update": "Update"
    };

    // Only the device can decide whether a published image is installable.
    function hasOffer(result) {
        return ["available", "install_failed"].includes(result?.state) && !!result.tag;
    }

    async function poll(result, status, pending, timeout) {
        const deadline = Date.now() + timeout;
        while (pending.includes(result?.state) && Date.now() < deadline) {
            await new Promise(resolve => setTimeout(resolve, 750));
            result = await status(false);
        }
        return result;
    }

    async function check(status, force = false) {
        return poll(await status(force), status, ["idle", "checking", "awaiting_clock"], 40000);
    }

    function mount(host, {currentVersion, status, install, onResult, onError, translate}) {
        for (const [name, callback] of Object.entries({currentVersion, status, install, onResult, onError})) {
            if (typeof callback !== "function") throw new TypeError("PandaOta requires " + name);
        }
        const root = host.attachShadow({mode: "open"});
        root.innerHTML = `
          <link rel="stylesheet">
          <section id="github-update">
            <h2 data-label="ota-github"></h2>
            <dl class="firmware-versions">
              <div><dt data-label="ota-current"></dt><dd id="firmware-current">—</dd></div>
              <div><dt data-label="ota-latest"></dt><dd id="firmware-latest">—</dd></div>
            </dl>
            <div id="github-update-status" role="status" hidden>
              <svg class="icon" aria-hidden="true" viewBox="0 0 24 24"><circle cx="12" cy="12" r="9.5"/><path d="m8 12 2.7 2.7L16.5 9"/></svg>
              <span id="github-message"></span>
            </div>
            <div class="actions">
              <button id="github-refresh" type="button" data-label="ota-refresh"></button>
              <button id="github-install" class="primary" type="button" aria-haspopup="dialog" hidden></button>
            </div>
          </section>
          <dialog id="release-dialog" aria-labelledby="release-title">
            <h2 id="release-title" tabindex="-1" autofocus>
              <span data-label="ota-notes"></span>
              <span id="release-version"></span>
            </h2>
            <div id="release-notes" tabindex="0"></div>
            <p id="release-empty" data-label="ota-no-notes" hidden></p>
            <div class="actions">
              <button id="release-cancel" type="button" data-label="btn-cancel"></button>
              <button id="release-confirm" class="primary" type="button"></button>
            </div>
          </dialog>`;
        root.querySelector("link").href = stylesheet;
        const byId = id => root.getElementById(id);
        const refresh = byId("github-refresh"), action = byId("github-install");
        const dialog = byId("release-dialog"), confirm = byId("release-confirm");
        const notes = byId("release-notes"), banner = byId("github-update-status");
        const text = key => translate?.(key, english[key]) ?? english[key];
        let offer, message, checking = false, installing = false, busy = false;

        function render() {
            for (const node of root.querySelectorAll("[data-label]"))
                node.textContent = text(node.dataset.label);
            const newer = !!offer && !offer.reinstall;
            banner.hidden = !newer && !message;
            banner.classList.toggle("available", newer);
            byId("github-message").textContent = newer ? text("alert-fw-update-text") : message ? text(message) : "";
            confirm.textContent = action.textContent = text(offer?.reinstall ? "ota-github-reinstall" : "btn-update");
            refresh.disabled = busy || checking || installing;
            action.hidden = !offer;
            confirm.disabled = action.disabled = !offer || refresh.disabled;
        }

        async function loadVersion() {
            try {
                const version = await currentVersion();
                if (version) byId("firmware-current").textContent = version;
            } catch { /* The installed version can be retried independently of GitHub. */ }
        }

        async function refreshRelease(force = false) {
            if (checking || installing || busy || dialog.open) return;
            checking = true;
            offer = null;
            message = "ota-github-checking";
            byId("firmware-latest").textContent = "—";
            host.hidden = false;
            render();
            void loadVersion();
            try {
                const result = await check(status, force);
                host.hidden = !result || result.state === "disabled";
                if (host.hidden) return;
                byId("firmware-latest").textContent = result.published_tag || result.tag || "—";
                if (hasOffer(result)) {
                    offer = result;
                    message = null;
                } else {
                    message = ["current", "no_release", "no_asset"].includes(result.state)
                        ? "ota-github-unavailable" : "ota-github-check-failed";
                }
            } catch (error) {
                host.hidden = error.status === 404;
                message = "ota-github-check-failed";
            } finally {
                checking = false;
                render();
            }
        }

        function review() {
            if (!offer || action.disabled || dialog.open) return;
            byId("release-version").textContent = offer.tag;
            if (globalThis.renderPandaReleaseNotes) renderPandaReleaseNotes(notes, offer.notes);
            else {
                notes.textContent = offer.notes || "";
                notes.hidden = !notes.textContent.trim();
            }
            byId("release-empty").hidden = !notes.hidden;
            dialog.showModal();
            notes.scrollTop = 0;
        }

        refresh.onclick = () => refreshRelease(true);
        action.onclick = review;
        byId("release-cancel").onclick = () => dialog.close();
        confirm.onclick = async () => {
            if (!dialog.open || !offer || confirm.disabled) return;
            dialog.close();
            installing = true;
            render();
            let result;
            try {
                result = await poll(await install(offer.tag), status, ["installing"], 150000);
            } catch (error) {
                installing = false;
                offer = null;
                render();
                onError(error);
                void refreshRelease();
                return;
            }
            installing = false;
            if (result?.state === "staged") {
                offer = null;
                busy = true;
            }
            render();
            onResult(result);
        };

        void refreshRelease();
        return {
            refresh: refreshRelease, review, render,
            setBusy(value) {
                busy = value;
                if (busy && dialog.open) dialog.close();
                render();
            }
        };
    }

    return {mount, check, hasOffer};
})();
