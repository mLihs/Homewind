/**
 * Fan setup mode page. One manufacturer (chosen before the mode), 4 slots as a draft on
 * Homewind, login and fan list as a modal flow like Setup Sensors. Each change is stored as
 * soon as its connection check passed; Done ends the mode. Secrets stay on
 * Homewind: the state carries list indices, names and secret lengths only.
 */
(() => {
  "use strict";

  const H = { "X-Homewind": "1" };
  const $ = (id) => document.getElementById(id);
  const esc = (s) => String(s == null ? "" : s).replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);
  const MAKER = { xiaomi: "Xiaomi", dyson: "Dyson" };
  const REGIONS = [
    ["auto", "Automatic (about 40 seconds)"], ["de", "Europe"], ["us", "United States"],
    ["sg", "Singapore"], ["ru", "Russia"], ["i2", "India (i2)"], ["in", "India (in)"],
    ["tw", "Taiwan"], ["cn", "Mainland China"],
  ];
  const ERRORS = {
    bad_input: "Some values are invalid. Check the fields and try again.",
    unsupported: "Homewind does not support this fan.",
    list_changed: "The list has changed. Select the fan again.",
    full: "All 4 slots are in use. Remove a fan first.",
    in_other_slot: "This fan is already in another slot.",
    busy: "Homewind is still busy with the last step.",
    not_ready: "Homewind is not ready for this step yet. Try again in a moment.",
    network: "Homewind is not reachable. Check your Wi-Fi and try again.",
    ending: "Fan Setup is already ending.",
    checking: "Homewind is checking a fan. Try again in a moment.",
    secret_required: "A new IP address needs the MQTT password again.",
    no_session: "This browser has no fan setup session. Use the browser that started the setup.",
  };
  const BADGE = { new: "Not saved", replaced: "Not saved", updated: "Not saved" };
  const pending = (s) => !!BADGE[s.status];
  const checking = (s) => s.check === "pending" || s.check === "running";
  const checkText = (s) => checking(s) ? "Checking…"
    : ({ ok: "Connected", unreachable: "Not reachable", no_ip: "No IP found",
      rejected: type() === "dyson" ? "Password rejected" : "Token rejected" })[s.check] || "";
  const sentence = (t) => /[.…]$/.test(t) ? t : t + ".";
  const CHECK_HINT = {
    get rejected() { return `Enter the ${type() === "dyson" ? "password" : "token"} again with Edit Manually.`; },
    unreachable: "Check that the fan is on and the IP address is correct. You can still save it.",
    no_ip: "Homewind found no IP for this fan. Enter it with Edit Manually, or save: Homewind looks again after the restart.",
  };
  // Dyson markets; the Dyson login needs the country of the account
  const COUNTRIES = [
    ["AU", "Australia"], ["AT", "Austria"], ["BE", "Belgium"], ["CA", "Canada"], ["CN", "China"],
    ["CZ", "Czechia"], ["DK", "Denmark"], ["FI", "Finland"], ["FR", "France"], ["DE", "Germany"],
    ["HK", "Hong Kong"], ["IN", "India"], ["IE", "Ireland"], ["IT", "Italy"], ["JP", "Japan"],
    ["LU", "Luxembourg"], ["MY", "Malaysia"], ["MX", "Mexico"], ["NL", "Netherlands"], ["NZ", "New Zealand"],
    ["NO", "Norway"], ["PL", "Poland"], ["PT", "Portugal"], ["SG", "Singapore"], ["KR", "South Korea"],
    ["ES", "Spain"], ["SE", "Sweden"], ["CH", "Switzerland"], ["TW", "Taiwan"],
    ["AE", "United Arab Emirates"], ["GB", "United Kingdom"], ["US", "United States"],
  ];
  const PICKER_ITEM = 40;  // .picker-item height in app.css

  let S = null;       // last /setup/state
  let flow = null;    // open modal flow
  let ended = false;
  let failures = 0;
  let lastSig = "";
  let pendingOpen = null;
  let loopTimer = null;
  let failShown = false;

  const errorText = (r) => r.error === "wait" ? `Wait ${r.wait_s} s before requesting another code.`
    : ERRORS[r.error] || `Error ${r.status}`;

  async function post(path, data) {
    try {
      const r = await fetch(path, { method: "POST", headers: H, body: new URLSearchParams(data || {}) });
      let j = {};
      try { j = await r.json(); } catch (e) { /* no JSON body */ }
      return Object.assign({ status: r.status }, j, { ok: r.ok });
    } catch (e) {
      return { ok: false, status: 0, error: "network" };
    }
  }

  // ---- Modal: markup and classes of the Homewind WebUI ----
  const bd = $("app-modal-backdrop");
  const mTitle = bd.querySelector(".app-modal-title");
  const mSub = bd.querySelector(".app-modal-subline");
  const mIcon = bd.querySelector(".app-modal-icon-wrapper");
  const mBody = $("app-modal-body");
  const mFoot = bd.querySelector(".app-modal-footer");
  const mClose = bd.querySelector(".app-modal-close");
  const modalEl = bd.querySelector(".app-modal");
  let onClose = null;

  function modal(o) {
    mTitle.textContent = o.title || "";
    mSub.textContent = o.sub || "";
    mSub.style.display = o.sub ? "block" : "none";
    mIcon.style.backgroundImage = o.icon ? `var(${o.icon})` : "";
    mIcon.style.display = o.icon ? "block" : "none";
    mBody.innerHTML = o.body || "";
    mFoot.textContent = "";
    mFoot.classList.toggle("app-modal-footer-vertical", !!o.vertical);
    const buttons = o.buttons || [];
    mFoot.style.display = buttons.length ? "" : "none";
    for (const b of buttons) {
      const e = document.createElement("button");
      e.type = "button";
      e.className = `btn btn-regular ${b.disabled ? "btn-inactive" : b.cls || "btn-tertiary"}`;
      e.textContent = b.label;
      e.disabled = !!b.disabled;
      e.onclick = b.click;
      mFoot.append(e);
    }
    // Same layout rules as the WebUI dialogs (app.js layoutModal)
    if (buttons.length === 1 && !buttons[0].cls) mFoot.firstChild.classList.replace("btn-tertiary", "btn-secondary");
    const showClose = !o.noClose && !buttons.some((b) => /^(Close|Cancel)$/.test(b.label));
    modalEl.classList.toggle("is-form", !!mBody.querySelector("input, .picker-wrapper, .sensor-list, .detail-row, .dyson-fan-form"));
    modalEl.classList.toggle("has-close", showClose);
    mClose.hidden = !showClose;
    onClose = o.noClose ? null : o.onClose || closeModal;
    bd.classList.add("is-open");
    bd.setAttribute("aria-hidden", "false");
    document.body.classList.add("app-modal-open");
    $("page").inert = true;
    const f = o.focus && mBody.querySelector(o.focus);
    if (f) f.focus();
  }

  function closeModal() {
    flow = null;
    onClose = null;
    // No entered key or password stays in the hidden dialog; the rest goes after the fade-out
    mBody.querySelectorAll("input").forEach((i) => { i.value = ""; });
    setTimeout(() => { if (!bd.classList.contains("is-open")) mBody.textContent = ""; }, 200);
    bd.classList.remove("is-open");
    bd.setAttribute("aria-hidden", "true");
    document.body.classList.remove("app-modal-open");
    $("page").inert = false;
    lastSig = "";
    render();
  }

  mClose.onclick = () => onClose && onClose();
  document.addEventListener("keydown", (e) => { if (e.key === "Escape" && onClose) onClose(); });

  const errBox = () => `<div class="fan-modal-error" id="merr" aria-live="polite"></div>`;
  const field = (label, attrs) => `<div class="hr-modal-label">${label}</div>` +
    `<input class="fan-token-input fan-token-input-full" ${/autocomplete=/.test(attrs) ? "" : 'autocomplete="off" '}spellcheck="false" ${attrs}>`;

  function showErr(text) {
    const e = $("merr");
    if (!e) return;
    e.textContent = text || "";
    e.classList.toggle("is-visible", !!text);
  }

  // ---- Slots ----
  const type = () => (S && S.draft && S.draft.type) || "none";
  const L = () => (S && S.login) || {};
  const fanTitle = (f) => f.name || f.model || (type() === "dyson" && f.product ? `Dyson ${f.product}` : "Fan");

  function fanDetail(f) {
    const parts = [];
    if (type() === "dyson") parts.push(f.id);
    else if (f.model && f.model !== f.name) parts.push(f.model);
    parts.push(f.ip || (type() === "dyson" ? "IP found automatically" : "No IP"));
    return parts.filter(Boolean).join(" · ");
  }

  function render() {
    const d = S && S.draft;
    if (!d || !d.ready) return;
    const sig = JSON.stringify([d, S.idle_left_s < 120 ? S.idle_left_s : 0]);
    if (sig === lastSig) return;
    lastSig = sig;
    $("sub").textContent = `${MAKER[d.type] || "No"} fans · Fans and sensors are off until the setup ends.`;
    // Fans fill the slots in order, so the WebUI's "Fan N" is always slot N
    const nextFree = d.slots.findIndex((s) => s.status === "free" || s.status === "removed");
    $("slots").innerHTML = d.slots.map((s, k) => {
      let name = `Slot ${k + 1} · Empty`;
      let status = "";
      let btn = k === nextFree
        ? `<button class="btn btn-small btn-cta" type="button" data-add="${k}">Add</button>`
        : `<button class="btn btn-small btn-inactive" type="button" disabled>Add</button>`;
      if (s.status !== "free" && s.status !== "removed") {
        name = esc(fanTitle(s));
        if (BADGE[s.status]) name += `<span class="chip chip-neutral">${BADGE[s.status]}</span>`;
        status = `<span class="sensor-battery">${esc([fanDetail(s), checkText(s)].filter(Boolean).join(" · "))}</span>`;
        btn = `<button class="btn btn-small btn-tertiary" type="button" data-edit="${k}">Edit</button>`;
      }
      return `<div class="sensor-tile"><div class="sensor-info"><div class="sensor-text">` +
        `<div class="sensor-name">${name}</div>${status ? `<div class="sensor-status">${status}</div>` : ""}</div></div>${btn}</div>`;
    }).join("");
    const notes = [];
    if (d.slots.some(checking)) notes.push("Homewind checks each new fan before saving it.");
    if (S.idle_left_s < 120) notes.push(`Fan Setup ends in ${S.idle_left_s} s without activity.`);
    $("note").textContent = notes.join(" ");
  }

  $("slots").onclick = (e) => {
    const b = e.target.closest("button");
    if (!b) return;
    if (b.dataset.add) startFlow(+b.dataset.add);
    else if (b.dataset.edit) openSlot(+b.dataset.edit);
  };

  function openSlot(k) {
    const s = S.draft.slots[k];
    if (s.status === "free" || s.status === "removed") return startFlow(k);
    flow = { kind: type(), slot: k, sel: new Set(), step: "slot" };
    const f = s;
    const dyson = type() === "dyson";
    const rows = [
      ["Model", f.model], ["Serial number", dyson ? f.id : ""], ["Product type", f.product],
      ["IP address", f.ip || (dyson ? "Found automatically" : "")],
      [dyson ? "MQTT password" : "Token", f.secret_len ? `Set (${f.secret_len} characters)` : ""],
      ["Replaces", s.status === "replaced" ? fanTitle(s.was) : ""],
      ["Check", [checkText(s), CHECK_HINT[s.check]].filter(Boolean).join(". ")],
    ].filter((r) => r[1]);
    const buttons = [];
    if (s.check === "unreachable" || s.check === "no_ip") {
      if (pending(s)) buttons.push({ label: "Save Anyway", cls: "btn-cta", click: () => slotCall("/setup/draft/accept", k) });
    }
    buttons.push({ label: "Replace Fan", cls: "btn-primary", click: () => startFlow(k) });
    buttons.push({ label: "Edit Manually", cls: "btn-secondary", click: () => go("manual") });
    if (pending(s)) buttons.push({ label: "Discard Change", cls: "btn-secondary", click: () => slotCall("/setup/draft/undo", k) });
    buttons.push({ label: "Remove Fan", cls: "btn-danger", click: () => confirmRemove(k) });
    buttons.push({ label: "Close", click: closeModal });
    modal({
      title: fanTitle(f),
      sub: `Slot ${k + 1}${BADGE[s.status] ? ` · ${BADGE[s.status]}` : ""}`,
      body: `<div>${rows.map(([a, b]) => `<div class="detail-row"><div class="detail-label">${a}</div><div class="detail-value">${esc(b)}</div></div>`).join("")}</div>${errBox()}`,
      buttons,
      vertical: true,
    });
  }

  function confirmRemove(k) {
    const s = S.draft.slots[k];
    modal({
      title: "Remove Fan?",
      body: `<div class="modal-content-wrapper"><p class="modal-text">Homewind removes ${esc(fanTitle(s))} from slot ${k + 1} right away.</p></div>${errBox()}`,
      buttons: [{ label: "Cancel", click: () => openSlot(k) }, { label: "Remove Fan", cls: "btn-danger", click: () => slotCall("/setup/draft/remove", k) }],
    });
  }

  async function slotCall(path, k) {
    const r = await post(path, { slot: k });
    if (!r.ok) return showErr(errorText(r));
    closeModal();
    refresh();
  }

  // ---- Flow: login, fan list, manual entry ----
  // A command is finished once the login task has counted it and is idle again.
  const done = () => flow.seq !== undefined && (L().seq || 0) > flow.seq && !L().busy;
  const flowTitle = () => flow.slot >= 0 && !["free", "removed"].includes(S.draft.slots[flow.slot].status)
    ? `Replace Fan in Slot ${flow.slot + 1}` : `Add ${MAKER[flow.kind]} Fan`;
  const TASK_CMD = { dyson_code: "code", dyson_login: "verify", xiaomi_qr: "qr", xiaomi_login: "qr", xiaomi_scan: "region" };

  function startFlow(slot) {
    const kind = type();
    if (!MAKER[kind]) return;
    flow = { kind, slot, sel: new Set() };
    const l = L();
    if (l.busy && TASK_CMD[l.task]) {
      flow.seq = (l.seq || 1) - 1;
      flow.cmd = TASK_CMD[l.task];
      return go("run");
    }
    if (kind === "xiaomi") go(l.xiaomi_logged_in && (l.xiaomi || []).length ? "list" : "region");
    else go((l.dyson || []).length ? "list" : l.dyson_code_sent ? "code" : "email");
  }

  function go(step, msg) {
    flow.step = step;
    flow.msg = msg || "";
    flow.sig = "";
    ({ region: drawRegion, email: drawEmail, code: drawCode, run: drawRun, list: drawList, manual: drawManual, check: drawCheck })[step]();
  }

  function flowUpdate() {
    if (flow.step === "run") {
      if (done()) finish();
      else drawRun();
    } else if (flow.step === "list") {
      drawList();
    } else if (flow.step === "check") {
      drawCheck();
    } else if (flow.step === "region" && !flow.msg) {
      showErr(regionWait());
    }
  }

  // Firmware texts name the HTTP status; a 401 gets a hint what to check instead
  const dysonText = (m) => /^Dyson request code: HTTP 401/.test(m) ? "Dyson did not accept the request. Check the email address and the account country."
    : /^Dyson login: HTTP 401/.test(m) ? "Dyson did not accept the login. Check the code and the password." : m;

  function finish() {
    const l = L();
    const cmd = flow.cmd;
    flow.seq = undefined;
    if (flow.kind === "xiaomi") {
      if (!l.error) go("list", l.msg);
      else go(l.xiaomi_logged_in ? "list" : "region", l.msg);
    } else if (cmd === "code") {
      go(l.error ? "email" : "code", l.error ? dysonText(l.msg) : "");
    } else if (l.error) {
      go(l.dyson_code_sent ? "code" : "email", dysonText(l.msg));
    } else {
      go("list");
    }
  }

  async function command(path, data, cmd) {
    const seq = L().seq || 0;
    const r = await post(path, data);
    if (!flow) return;
    if (!r.ok) return showErr(errorText(r));
    flow.seq = seq;
    flow.cmd = cmd;
    go("run");
  }

  function stopLogin() {
    post("/setup/login/cancel");
    closeModal();
  }

  function regionWait() {
    const l = L();
    if (!l.ready) return "Homewind is connecting to the internet…";
    if (!l.time_ok) return "Homewind is setting its clock. Xiaomi needs the correct time.";
    return "";
  }

  function drawRegion() {
    const loggedIn = !!L().xiaomi_logged_in;
    if (!flow.region) flow.region = "auto";
    modal({
      title: flowTitle(),
      sub: loggedIn ? "Search another region" : "Step 1 of 3 · Region",
      body: `<div class="dyson-fan-form"><p class="modal-text">${loggedIn
        ? "Homewind searches your Mi Home account in the chosen region."
        : "Homewind logs in to your Mi Home account with a QR code. Choose the region of your Mi Home account."}</p>` +
        `<div class="hr-modal-label">Region</div>${pickerHtml("f-region", REGIONS)}</div>${errBox()}`,
      buttons: [
        { label: "Cancel", click: closeModal },
        { label: loggedIn ? "Search" : "Get QR Code", cls: "btn-cta", click: () => {
          command(loggedIn ? "/setup/xiaomi/region" : "/setup/xiaomi/start", { region: flow.region }, loggedIn ? "region" : "qr");
        } },
      ],
    });
    picker("f-region", REGIONS, "region");
    showErr(flow.msg || regionWait());
  }

  const pickerHtml = (id, list) => `<div class="picker-wrapper"><div class="picker-window" id="${id}"><div class="picker-spacer"></div>` +
    `${list.map(([v, n]) => `<div class="picker-item" data-v="${v}">${n}</div>`).join("")}<div class="picker-spacer"></div></div><div class="picker-highlight"></div></div>`;

  // Scroll wheel like the heart rate range picker of the WebUI; sets flow[key].
  function picker(id, list, key) {
    const win = $(id);
    const items = [...win.querySelectorAll(".picker-item")];
    const mark = (idx) => {
      items.forEach((el, j) => el.classList.toggle("active", j === idx));
      flow[key] = items[idx].dataset.v;
    };
    const scrollTo = (idx, smooth) => win.scrollTo({
      top: items[idx].offsetTop + PICKER_ITEM / 2 - win.clientHeight / 2, behavior: smooth ? "smooth" : "auto",
    });
    const start = Math.max(0, list.findIndex(([v]) => v === flow[key]));
    mark(start);
    scrollTo(start, false);
    let frame = 0;
    win.addEventListener("scroll", () => {
      if (frame) return;
      frame = requestAnimationFrame(() => {
        frame = 0;
        const center = win.scrollTop + win.clientHeight / 2;
        const idx = Math.round((center - items[0].offsetTop - PICKER_ITEM / 2) / PICKER_ITEM);
        mark(Math.min(items.length - 1, Math.max(0, idx)));
      });
    });
    win.addEventListener("click", (e) => {
      const idx = items.indexOf(e.target.closest(".picker-item"));
      if (idx >= 0) scrollTo(idx, true);
    });
  }

  function drawEmail() {
    const lang = navigator.language || "";
    const local = /^[a-z]{2}-[A-Z]{2}$/.test(lang);
    flow.lang = local ? lang.slice(0, 2) : "en";
    if (!flow.country) flow.country = local && COUNTRIES.some(([c]) => c === lang.slice(3)) ? lang.slice(3) : "DE";
    modal({
      title: flowTitle(),
      sub: "Step 1 of 3 · Email",
      body: `<div class="dyson-fan-form"><p class="modal-text">Homewind logs in to your Dyson account. Dyson sends a code to your email.</p>` +
        field("Email address", `id="f-email" type="email" autocomplete="username" maxlength="127" value="${esc(flow.email || "")}"`) +
        `<div class="hr-modal-label">Account country</div>${pickerHtml("f-country", COUNTRIES)}` +
        `</div>${errBox()}`,
      buttons: [{ label: "Cancel", click: closeModal }, { label: "Request Code", cls: "btn-cta", click: dysonCode }],
      focus: "#f-email",
    });
    picker("f-country", COUNTRIES, "country");
    showErr(flow.msg);
  }

  function dysonCode() {
    flow.email = $("f-email").value.trim();
    if (!flow.email.includes("@")) return showErr("Enter an email address.");
    command("/setup/dyson/code", { email: flow.email, country: flow.country, culture: `${flow.lang}-${flow.country}` }, "code");
  }

  function drawCode() {
    modal({
      title: flowTitle(),
      sub: "Step 2 of 3 · Log in",
      body: `<div class="dyson-fan-form"><p class="modal-text">Dyson sent a code to ${esc(flow.email || "your email address")}. Enter it with your Dyson password.</p>` +
        field("Code from the email", `id="f-code" inputmode="numeric" autocomplete="one-time-code" maxlength="15"`) +
        field("Dyson password", `id="f-pw" type="password" autocomplete="current-password" maxlength="127"`) +
        `<p class="modal-text-muted">Homewind uses the password once to log in and does not save it.</p></div>${errBox()}`,
      buttons: [{ label: "Back", click: () => go("email") }, { label: "Log In", cls: "btn-cta", click: dysonVerify }],
      focus: "#f-code",
    });
    showErr(flow.msg);
  }

  function dysonVerify() {
    const code = $("f-code").value.trim();
    const pw = $("f-pw");
    if (!code || !pw.value) return showErr("Enter the code and your password.");
    const data = { code, password: pw.value };
    pw.value = "";
    command("/setup/dyson/verify", data, "verify");
  }

  function runSub() {
    const t = L().task;
    if (flow.kind === "xiaomi") {
      if (flow.cmd === "region") return "Searching";
      return t === "xiaomi_qr" ? "Step 2 of 3 · Log in" : "Step 3 of 3 · Fans";
    }
    return flow.cmd === "code" ? "Step 1 of 3 · Email" : "Step 2 of 3 · Log in";
  }

  function drawRun() {
    const l = L();
    if (flow.kind === "xiaomi" && l.qr) {
      if (flow.sig !== `qr${l.qr}`) {
        flow.sig = `qr${l.qr}`;
        modal({
          title: flowTitle(),
          sub: "Step 2 of 3 · Log in",
          body: `<img class="setup-qr" src="${esc(l.qr)}" alt="QR code for Mi Home">` +
            `<p class="modal-text">Open Mi Home on your phone, scan the code and confirm the login.</p>` +
            `<p class="modal-text-muted" id="qr-left"></p>` +
            (/^https:\/\//.test(l.login_url || "") ? `<a class="setup-link" href="${esc(l.login_url)}" target="_blank" rel="noreferrer">On this phone? Open the login page instead.</a>` : ""),
          buttons: [{ label: "Cancel", click: stopLogin }],
          onClose: stopLogin,
        });
      }
      $("qr-left").textContent = `The code expires in ${l.qr_left_s} s.`;
      return;
    }
    const sub = runSub();
    if (flow.sig !== `run${sub}`) {
      flow.sig = `run${sub}`;
      modal({
        title: flowTitle(),
        sub,
        body: `<div class="discover-modal"><div class="discover-icon"></div><p class="modal-text" id="run-msg"></p>` +
          `<p class="modal-text-muted" id="run-found"></p></div>`,
        buttons: [{ label: flow.cmd === "region" || L().task === "xiaomi_scan" ? "Stop Search" : "Cancel", click: stopLogin }],
        onClose: stopLogin,
      });
    }
    $("run-msg").textContent = l.msg || "Working…";
    const found = flow.kind === "xiaomi" ? (l.xiaomi || []).length : 0;
    $("run-found").textContent = found ? `${found} ${found === 1 ? "fan" : "fans"} found so far` : "";
  }

  const listItems = () => (flow.kind === "xiaomi" ? L().xiaomi : L().dyson) || [];
  const supported = (it) => flow.kind === "xiaomi" || it.support === "ok" || it.support === "experimental";

  function drawList() {
    const items = listItems();
    const inSlot = S.draft.in_slot || [];
    const sig = JSON.stringify([items, inSlot, [...flow.sel]]);
    if (flow.sig === sig) return;
    flow.sig = sig;
    const single = flow.slot >= 0;
    const slotOf = (it) => (inSlot[it.i] == null ? -1 : inSlot[it.i]);
    // Fans already in another slot are not offered; the fan of the slot being replaced is marked
    const shown = items.filter((it) => slotOf(it) < 0 || slotOf(it) === flow.slot);
    const rows = shown.map((it) => {
      const k = slotOf(it);
      const off = !supported(it);
      const detail = flow.kind === "xiaomi"
        ? [it.model, it.ip || "No IP", it.online ? "" : "Offline"]
        : [it.model, it.serial, !off && it.support === "experimental" ? "Experimental" : ""];
      const sel = flow.sel.has(it.i);
      return `<div class="sensor-item${sel ? " selected" : ""}${off ? " is-off" : ""}" data-i="${it.i}"><div class="sensor-text">` +
        `<div class="sensor-name">${esc(it.name || it.model)}</div><span class="sensor-battery">${esc(detail.filter(Boolean).join(" · "))}</span></div>` +
        `${off ? `<span class="chip chip-neutral">Not supported</span>` : ""}${k >= 0 ? `<span class="chip chip-success">Current</span>` : ""}${sel ? `<div class="sensor-check"></div>` : ""}</div>`;
    }).join("");
    const xiaomi = flow.kind === "xiaomi";
    const empty = shown.length ? "" : `<p class="modal-text-muted">${items.length
      ? "All fans from this account are already added." : xiaomi
      ? "No fans found. Try another region." : "No fans in this Dyson account."}</p>`;
    const scroll = mBody.scrollTop;
    modal({
      title: `Found ${MAKER[flow.kind]} Fans`,
      sub: single ? `Select the fan for slot ${flow.slot + 1}` : "Select the fans for Homewind",
      body: `${flow.msg ? `<p class="modal-text-muted">${esc(flow.msg)}</p>` : ""}` +
        `<div class="select-sensor"><div class="sensor-list" id="f-list">${rows}</div></div>${empty}${errBox()}` +
        `<button type="button" class="setup-link" id="f-manual">Enter Manually</button>`,
      buttons: [
        { label: xiaomi ? "Search Region" : "Log In Again", click: () => go(xiaomi ? "region" : "email") },
        { label: single ? "Use" : "Add", cls: "btn-cta", disabled: !flow.sel.size, click: addSelected },
      ],
    });
    mBody.scrollTop = scroll;
    $("f-manual").onclick = () => { flow.fromList = true; go("manual"); };
    $("f-list").onclick = (e) => {
      const row = e.target.closest(".sensor-item");
      if (!row || row.classList.contains("is-off")) return;
      const i = +row.dataset.i;
      if (flow.sel.has(i)) {
        flow.sel.delete(i);
      } else {
        if (single) flow.sel.clear();
        flow.sel.add(i);
        const fresh = [...flow.sel].filter((j) => (inSlot[j] == null ? -1 : inSlot[j]) < 0).length;
        if (!single && fresh > S.draft.free) {
          flow.sel.delete(i);
          return showErr(`Only ${S.draft.free} free ${S.draft.free === 1 ? "slot" : "slots"}.`);
        }
      }
      drawList();
    };
  }

  async function addSelected() {
    const items = listItems();
    const ids = [];
    for (const i of flow.sel) {
      const it = items.find((x) => x.i === i);
      if (!it) continue;
      const id = flow.kind === "xiaomi" ? it.did : it.serial;
      const r = await post("/setup/draft/add", { i, id, slot: flow.slot });
      if (!flow) return;
      if (!r.ok) {
        flow.sel.clear();
        await refresh();
        if (!flow) return;
        flow.sig = "";
        drawList();
        return showErr(`${it.name || it.model}: ${errorText(r)}`);
      }
      ids.push(id);
    }
    await refresh();
    if (!flow) return;
    flow.watch = S.draft.slots.map((s, k) => (ids.includes(s.id) ? k : -1)).filter((k) => k >= 0);
    go("check");
  }

  // Stays open while Homewind checks the added or edited fans; closes by itself when all connected.
  function drawCheck() {
    const added = flow.watch.map((k) => ({ s: S.draft.slots[k], k }))
      .filter(({ s }) => s && s.status !== "free" && s.status !== "removed");
    if (!flow.since) flow.since = Date.now();
    // A Xiaomi check takes a fraction of a second: the spinner stays 1 s, so the step is visible
    const held = Date.now() - flow.since < 1000;
    if (held) setTimeout(() => { if (flow && flow.step === "check") drawCheck(); }, 1000 - (Date.now() - flow.since));
    const passed = (s) => s.check === "ok" || s.check === "none";
    const running = held || added.some(({ s }) => checking(s) || (s.check === "ok" && pending(s)));
    const several = added.length > 1;
    if (!running && added.every(({ s }) => passed(s))) {
      if (!added.some(({ s }) => s.check === "ok")) return closeModal();
      if (flow.sig === "saved") return;
      flow.sig = "saved";
      const f = flow;
      setTimeout(() => { if (flow === f) closeModal(); }, 1500);
      return modal({
        title: several ? "Fans Saved" : "Fan Saved",
        icon: "--icon-checked-filled-svg-data",
        body: `<div class="modal-content-centered"><p class="modal-text">${esc(added.map(({ s }) => fanTitle(s)).join(", "))} saved.</p></div>`,
        buttons: [{ label: "Close", click: closeModal }],
      });
    }
    const sig = running ? "running" : added.map(({ s }) => s.check).join();
    if (flow.sig === sig) return;
    flow.sig = sig;
    if (running) {
      return modal({
        title: several ? "Checking Fans…" : "Checking Fan…",
        icon: "--icon-spinner-svg-data",
        body: `<div class="modal-content-centered"><p class="modal-text">Homewind checks the ${type() === "dyson" ? "password" : "token"}, ` +
          `then saves the ${several ? "fans" : "fan"}.</p></div>`,
        buttons: [{ label: "Continue in Background", click: closeModal }],
      });
    }
    const failed = added.filter(({ s }) => s.check !== "ok" && s.check !== "none");
    const rejected = failed.find(({ s }) => s.check === "rejected");
    const lines = failed.map(({ s, k }) => `<p class="modal-text">${esc(`Slot ${k + 1} (${fanTitle(s)}): ${sentence(checkText(s))} ${CHECK_HINT[s.check] || ""}`)}</p>`);
    const each = async (path, list) => {
      for (const { k } of list) await post(path, { slot: k });
      closeModal();
      refresh();
    };
    const buttons = [{ label: "Discard", click: () => each("/setup/draft/undo", failed) }];
    if (rejected) buttons.push({ label: "Edit Manually", cls: "btn-cta", click: () => { openSlot(rejected.k); go("manual"); } });
    else buttons.push({ label: "Save Anyway", cls: "btn-cta", click: () => each("/setup/draft/accept", failed) });
    modal({
      title: rejected ? (type() === "dyson" ? "Password Rejected" : "Token Rejected") : `${several ? "Fans" : "Fan"} Not Reachable`,
      icon: "--icon-error-svg-data",
      body: `<div class="modal-content-wrapper">${lines.join("")}</div>`,
      buttons,
    });
  }

  function drawManual() {
    const s = flow.slot >= 0 ? S.draft.slots[flow.slot] : null;
    const f = s && s.status !== "free" && s.status !== "removed" ? s : null;
    const keep = (n) => f ? `placeholder="Unchanged (${f.secret_len} characters)"` : `placeholder="${n}"`;
    const v = (x) => `value="${esc(f ? x : "")}"`;
    const body = flow.kind === "xiaomi"
      ? field("Token", `id="f-secret" maxlength="32" ${keep("32 characters")}`) +
        field("IP address", `id="f-ip" maxlength="15" inputmode="decimal" placeholder="e.g. 192.168.1.50" ${v(f && f.ip)}`) +
        field("Model (optional)", `id="f-model" maxlength="23" placeholder="e.g. dmaker.fan.p5" ${v(f && f.model)}`)
      : field("Serial number", `id="f-serial" maxlength="23" placeholder="e.g. K3G-EU-ABC1234A" ${v(f && f.id)}`) +
        field("Product type", `id="f-product" maxlength="7" placeholder="e.g. 438E" ${v(f && f.product)}`) +
        field("MQTT password", `id="f-secret" maxlength="89" ${keep("88 characters from the Dyson account")}`) +
        field("IP address (optional)", `id="f-ip" maxlength="15" inputmode="decimal" placeholder="Found automatically when empty" ${v(f && f.ip)}`);
    modal({
      title: f ? `Edit Fan in Slot ${flow.slot + 1}` : `Add ${MAKER[flow.kind]} Fan`,
      sub: "Manual entry",
      body: `<div class="dyson-fan-form">${body}</div>${errBox()}`,
      buttons: [
        { label: flow.fromList ? "Back" : "Cancel", click: () => flow.fromList ? go("list") : closeModal() },
        { label: "Save", cls: "btn-cta", click: applyManual },
      ],
    });
  }

  async function applyManual() {
    const v = (id) => ($(id) ? $(id).value.trim() : "");
    // Without a slot Homewind picks it (the fan's old slot, else a free one): watch what changed
    const before = S.draft.slots.map((s) => JSON.stringify(s));
    const r = await post("/setup/draft/manual", {
      slot: flow.slot, ip: v("f-ip"), secret: v("f-secret"), serial: v("f-serial"), product: v("f-product"), model: v("f-model"),
    });
    if (!flow) return;
    if (!r.ok) return showErr(errorText(r));
    await refresh();
    if (!flow) return;
    flow.watch = flow.slot >= 0 ? [flow.slot]
      : S.draft.slots.map((s, k) => (JSON.stringify(s) !== before[k] ? k : -1)).filter((k) => k >= 0);
    go("check");
  }

  // ---- Done ----
  $("btn-done").onclick = () => {
    const open = S && S.draft && S.draft.ready ? S.draft.slots.map((s, k) => ({ s, k })).filter(({ s }) => pending(s)) : [];
    if (!open.length) return finishSetup();
    modal({
      title: "Not Saved Yet",
      body: `<div class="modal-content-wrapper">${open.map(({ s, k }) =>
        `<p class="modal-text">${esc(`Slot ${k + 1} (${fanTitle(s)}): ${sentence(checkText(s) || "not saved")}`)}</p>`).join("")}` +
        `<p class="modal-text">Fan Setup ends without ${open.length > 1 ? "these fans" : "this fan"}.</p></div>`,
      buttons: [{ label: "Back", click: closeModal }, { label: "End Fan Setup", cls: "btn-cta", click: finishSetup }],
    });
  };

  function restarting(text) {
    ended = true;
    flow = null;
    modal({
      title: "Restarting Homewind…",
      icon: "--icon-spinner-svg-data",
      body: `<div class="modal-content-centered"><p class="modal-text">${text} This page reloads automatically.</p></div>`,
      noClose: true,
    });
  }

  async function finishSetup() {
    try { sessionStorage.setItem("hw_fan_setup_saved", "1"); } catch (e) { /* no result dialog then */ }
    restarting("Homewind restarts. Fans and sensors turn back on.");
    const r = await post("/setup/done");
    if (r.ok) {
      setTimeout(back, 8000);
      return;
    }
    ended = false;
    modal({
      title: "Fan Setup Not Ended",
      icon: "--icon-error-svg-data",
      body: `<div class="error-modal"><p class="modal-text-muted">${esc(errorText(r))}</p></div>`,
      buttons: [{ label: "Close", click: closeModal }],
    });
    clearTimeout(loopTimer);
    loop();
  }

  // lost: the state stopped answering; if the mode still runs, it was the network, so reload.
  async function back(lost) {
    try {
      const t = await (await fetch("/api/v1/system/info", { cache: "no-store" })).text();
      if (!t.includes("mode=fan_setup")) {
        location.href = "/";
        return;
      }
      if (lost) {
        location.reload();
        return;
      }
    } catch (e) { /* restarting */ }
    setTimeout(() => back(lost), 2000);
  }

  function otherDevice() {
    ended = true;
    $("sub").textContent = "Fans and sensors are off until the setup ends.";
    $("slots").innerHTML = `<div class="setup-elsewhere"><div class="setup-elsewhere-icon"></div>` +
      `<div class="setup-elsewhere-title">Running on Another Device</div>` +
      `<p class="modal-text">The fan setup was started on another device, or this page was reloaded while it started.</p>` +
      `<p class="modal-text-muted">Continue there, or end it here.</p></div>`;
    $("note").textContent = "";
    $("btn-done").textContent = "End Fan Setup";
  }

  // WebUI entry: the state reports once what to open ("add" or a slot).
  function intent() {
    if (S.open !== undefined) pendingOpen = S.open;
    if (pendingOpen === null || !S.draft || !S.draft.ready) return;
    const o = pendingOpen;
    pendingOpen = null;
    if (o === "add") startFlow(-1);
    else if (Number.isInteger(o) && o >= 0 && o < 4) openSlot(o);
  }

  async function refresh() {
    let r;
    try {
      r = await fetch("/setup/state", { cache: "no-store" });
    } catch (e) {
      r = null;
    }
    if (ended) return;
    if (r && r.status === 403) return otherDevice();
    if (!r || !r.ok) {
      if (++failures >= 3) {
        restarting("Fan Setup has ended.");
        back(true);
      }
      return;
    }
    failures = 0;
    S = await r.json();
    render();
    if (S.save_failed && !failShown) {
      failShown = true;
      flow = null;
      modal({
        title: "Fans Not Saved",
        icon: "--icon-error-svg-data",
        body: `<div class="error-modal"><p class="modal-text-muted">Homewind cannot save more changes. Tap Done, then open Fan Setup again.</p></div>`,
        buttons: [{ label: "Close", click: closeModal }],
      });
    }
    if (flow) flowUpdate();
    intent();
  }

  async function loop() {
    await refresh();
    const busy = S && S.draft && S.draft.slots && S.draft.slots.some(checking);
    if (!ended) loopTimer = setTimeout(loop, busy ? 500 : 1500);
  }

  loop();
})();
