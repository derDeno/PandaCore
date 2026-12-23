const assert = require("node:assert/strict");
const fs = require("node:fs");
const path = require("node:path");
const vm = require("node:vm");

const script = fs.readFileSync(path.join(__dirname, "../web/shared/i18n.js"), "utf8");

function page(locale, storage = new Map(), german = {Hello: "Hallo", "Count: {count}": "Anzahl: {count}"}) {
    function element(textContent, attributes = {}) {
        return {
            textContent,
            getAttribute(name) { return attributes[name] ?? null; },
            setAttribute(name, value) { attributes[name] = value; },
        };
    }
    const heading = element("Hello", {"data-i18n": ""});
    const status = element("");
    const button = element("", {"aria-label": "Close", "data-i18n-aria-label": ""});
    const document = {
        documentElement: {lang: "en"},
        querySelectorAll(selector) {
            const name = selector.slice(1, -1);
            return [heading, status, button].filter(node => node.getAttribute(name) !== null);
        },
    };
    let change;
    const select = {
        options: [{value: "en"}, {value: "de"}],
        addEventListener(event, handler) { if (event === "change") change = handler; },
    };
    const context = vm.createContext({document, navigator: {languages: [locale]}, localStorage: {
        getItem: key => storage.get(key), setItem: (key, value) => storage.set(key, value),
    }});
    vm.runInContext(script, context);
    const controller = context.createPandaCoreI18n(select, code => code === "en" ? {} : german);
    return {controller, heading, status, button, select, document, async choose(code) { select.value = code; await change(); }};
}

(async () => {
    const storage = new Map();
    const german = page("de-CH", storage);
    await german.controller.ready;
    assert.equal(german.document.documentElement.lang, "de");
    assert.equal(german.heading.textContent, "Hallo");
    assert.equal(german.button.getAttribute("aria-label"), "Close");
    german.controller.setMessage(german.status, "Count: {count}", {count: 2});
    assert.equal(german.status.textContent, "Anzahl: 2");
    await german.choose("en");
    assert.equal(german.heading.textContent, "Hello");
    assert.equal(german.status.textContent, "Count: 2");
    const reopened = page("de-CH", storage);
    await reopened.controller.ready;
    assert.equal(reopened.select.value, "en");
    for (const [locale, catalog] of [["fr-CA", undefined], ["de-CH", null]]) {
        const fallback = page(locale, new Map(), catalog);
        await fallback.controller.ready;
        assert.equal(fallback.document.documentElement.lang, "en");
        assert.equal(fallback.heading.textContent, "Hello");
    }
})().catch(error => { console.error(error); process.exitCode = 1; });
