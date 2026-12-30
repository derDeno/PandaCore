// Run with Node, Playwright and Chromium. No device or network is required.
const assert = require("node:assert/strict");
const path = require("node:path");
const { chromium } = require("playwright");

(async () => {
    const browser = await chromium.launch();
    try {
        const page = await browser.newPage({viewport: {width: 350, height: 630}});
        const errors = [];
        page.on("pageerror", error => errors.push(error.message));
        page.setDefaultTimeout(5000);
        await page.route("**/*", route => {
            const url = new URL(route.request().url());
            if (url.host !== "device.test") return route.abort();
            if (url.pathname === "/") return route.fulfill({contentType: "text/html", body: `
                <style>button {display:none} dialog {width:1px}</style>
                <div id="card" hidden></div>
                <script src="/shared/ota.js"></script>`});
            if (!["/shared/ota.js", "/shared/ota.css"].includes(url.pathname)) return route.abort();
            return route.fulfill({path: path.join(__dirname, "../web", url.pathname)});
        });
        await page.goto("http://device.test/");
        await page.evaluate(() => {
            window.requests = [];
            window.response = {state: "no_asset", published_tag: "v3.0.0"};
            window.cardApi = PandaOta.mount(document.getElementById("card"), {
                currentVersion: () => "2.0.0",
                status(force) {
                    requests.push(force);
                    return response;
                },
                install(tag) {
                    requests.push(tag);
                    response = {state: "staged"};
                    return {state: "installing"};
                },
                onResult: result => requests.push(result.state),
                onError: error => { throw error; }
            });
        });
        await page.waitForSelector("#github-refresh:enabled");
        assert.equal(await page.textContent("#firmware-latest"), "v3.0.0");
        assert.equal(await page.textContent("#firmware-current"), "2.0.0");
        assert.ok(await page.locator("#github-install").isHidden());
        await page.evaluate(() => {
            window.response = {state: "available", reinstall: true, tag: "v2.0.0", notes: "<b>Plain text</b>"};
        });
        await page.click("#github-refresh");
        await page.click("#github-install");
        assert.equal(await page.textContent("#release-confirm"), "Reinstall");
        assert.equal(await page.textContent("#release-notes"), "<b>Plain text</b>");
        assert.equal(await page.locator("#release-notes b").count(), 0);
        await page.keyboard.press("Escape");
        await page.evaluate(() => cardApi.setBusy(true));
        assert.ok(await page.locator("#github-refresh").isDisabled());
        assert.ok(await page.locator("#github-install").isDisabled());
        await page.evaluate(async () => {
            cardApi.setBusy(false);
            window.response = {state: "available", tag: "v2.1.0", notes: ""};
            await cardApi.refresh();
            cardApi.review();
        });
        assert.ok(await page.locator("#release-empty").isVisible());
        assert.equal(await page.textContent("#release-confirm"), "Update");
        assert.deepEqual(await page.evaluate(() => requests), [false, true, false]);
        await page.click("#release-confirm");
        await page.waitForFunction(() => requests.includes("staged"));
        assert.deepEqual(await page.evaluate(() => requests), [false, true, false, "v2.1.0", false, "staged"]);
        assert.ok(await page.locator("#github-install").isHidden());

        // A second host uses its own translations, API and independently loaded version.
        await page.evaluate(() => {
            const host = document.body.appendChild(document.createElement("div"));
            host.id = "second";
            window.secondCard = PandaOta.mount(host, {
                currentVersion: async () => "1.0.0",
                status(force) {
                    if (force) return {state: "available", tag: "v1.1.0"};
                    throw new Error("Offline");
                },
                install() { throw new Error("Stale offer"); },
                onResult() { throw new Error("Unexpected result"); },
                onError: error => requests.push(error.message),
                translate: (key, fallback) => key === "btn-update" ? "Aktualisieren" : fallback
            });
        });
        const second = page.locator("#second");
        await second.locator("#github-refresh:enabled").waitFor();
        assert.equal(await second.locator("#firmware-current").textContent(), "1.0.0");
        assert.ok(await second.locator("#github-install").isHidden());
        await second.locator("#github-refresh").click();
        await second.getByRole("button", {name: "Aktualisieren"}).click();
        await second.locator("#release-confirm").click();
        await second.locator("#github-refresh:enabled").waitFor();
        assert.equal(await page.evaluate(() => requests.at(-1)), "Stale offer");
        assert.ok(await second.locator("#github-install").isHidden());
        assert.ok(await page.locator("#card #github-refresh").isDisabled());
        assert.deepEqual(errors, []);
        console.log("Standalone OTA card passed");
    } finally {
        await browser.close();
    }
})().catch(error => { console.error(error); process.exitCode = 1; });
