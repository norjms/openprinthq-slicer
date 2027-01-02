// Which loaded spool prints each filament, and the print's settings, the way OrcaSlicer's own Send print job window does
// both (SelectMachine.cpp, AmsMappingPopup.cpp): its tiles, its window of AMS units and hotends, its rules and its words.
// What a printer has comes from the hub (/printers/{name}/loaded and /nozzles) and not from a Bambu connection, so the
// same window serves the printers OrcaSlicer has none for: one spool for each toolhead (Snapmaker U1 and other tool
// changers) and printers that say nothing about their filament.
(function () {
  const HEX = /^#?[0-9a-f]{6}/i, letter = (n) => String.fromCharCode(65 + n), tidy = (c) => HEX.test(c || "") ? "#" + c.replace("#", "").slice(0, 6) : "";
  const far = (a, b) => { const x = (c, i) => parseInt(c.slice(1 + 2 * i, 3 + 2 * i), 16); return Math.hypot(...[0, 1, 2].map((i) => x(a, i) - x(b, i))); };
  const sameType = (a, b) => a === b || a.startsWith(b + " ") || b.startsWith(a + " ");
  // Nylons with carbon fiber. A printer's screen often has one name for all of them, and the farm takes one for another too.
  const NYLON_CF = ["PA-CF", "PA6-CF", "PA11-CF", "PA12-CF", "PAHT-CF"];
  const alike = (a, b) => sameType(a, b) || [a, b].every((t) => NYLON_CF.includes(t));
  // Whether the spool a filament prints from is something else than it was sliced for, as far as the printer knows.
  const differs = (row) => !!row.need.free && !!row.at && !sameType(row.at.type, (row.need.type || "").toUpperCase());
  const ink = (c) => { const [r, g, b] = [1, 3, 5].map((i) => parseInt(c.slice(i, i + 2), 16)); return .299 * r + .587 * g + .114 * b < 140 ? "#fff" : "#262e30"; };
  const flows = (flow) => flow === "Hybrid" ? ["Standard", "High Flow"] : [flow || "Standard"];
  const fits = (nozzle, need) => !need.size || Math.abs((nozzle.diameter_mm || 0) - need.size) < .05 && flows(need.flow).includes(nozzle.volume_type || "Standard");
  const words = (n) => `${n.diameter_mm} mm ${(n.volume_type || "Standard").replace(/^(Standard|High Flow)$/, (w) => w.toLowerCase())}`;
  const UNITS = { ams: "AMS", ams_f1: "AMS Lite", n3f: "AMS 2 PRO", n3s: "AMS HT" };

  // A printer's slots as the window draws them: {units: [{title, kind, slots}], slots, switched, direct, dual, ...}
  function bank(loaded, holds) {
    if (!loaded || !loaded.slots) return null;
    const switched = !!(loaded.track_switch || {}).installed, dual = (loaded.nozzle_count || 1) > 1 && !loaded.slots.some((s) => s.ams_type === "Toolhead");
    const direct = loaded.slots.some((s) => s.ams_id === 32 || s.ams_id === 33), units = new Map(), rack = (holds || {}).rack || [];
    for (const slot of loaded.slots) {
      const { ams_id: ams, tray_id: at } = slot, live = slot.live, own = slot.assignment || {}, tool = slot.ams_type === "Toolhead";
      const kind = tool ? "tool" : ams === 255 ? "ext" : ams === 32 || ams === 33 ? "rack" : ams >= 128 ? "ht" : "ams";
      // An external spool of a printer with a hotend for each slot feeds the place its number counts down to from 255.
      const place = kind === "rack" ? at + 1 : kind === "ext" && direct ? (at === 0 ? 2 : at === 1 ? 1 : 11 - at) : 0;
      const label = tool ? `T${at + 1}` : kind === "ext" ? direct ? `${place}-Ext` : dual ? at ? "Ext-R" : "Ext-L" : "Ext"
        : kind === "rack" ? `${at + 1}` : kind === "ht" ? `HT-${letter(ams - 128)}` : `${letter(ams)}${at + 1}`;
      const title = tool ? "Toolheads" : kind === "ext" ? direct ? "External Spools" : label : ams === 32 ? "AMS-3H" : ams === 33 ? "AMS-3P"
        : `${UNITS[slot.module] || (kind === "ht" ? "AMS HT" : "AMS")}-${kind === "ht" ? ams - 127 : ams + 1}`;
      // What the printer says counts. Only where it says nothing about filament at all, the spool the hub has there does.
      const type = (live ? live.tray_type || "" : own.material || "").toUpperCase();
      const key = kind === "ext" && !direct ? title : tool ? "tool" : kind === "ext" ? "ext" : ams;
      if (!units.has(key)) units.set(key, { title, kind, slots: [] });
      units.get(key).slots.push({
        id: `${ams}.${at}`, ams_id: ams, tray_id: at, kind, place, label, reach: slot.extruders || [], told: !!live, exists: !!(live || {}).exists, type,
        state: type ? "filled" : kind === "ext" || (kind === "tool" && (!live || live.exists !== false)) ? "unknown" : "empty",
        color: tidy(live && live.tray_type ? live.tray_color : own.color) || "#cecece", name: own.name || (live || {}).tray_sub_brands || "",
        remain: live && live.remain > 0 && live.remain <= 100 ? live.remain : 100, left: own.remaining_g,
      });
    }
    if (switched && !units.has("Ext-L")) for (const label of ["Ext-L", "Ext-R"])
      units.set(label, { title: label, kind: "ext", slots: [{ id: label, kind: "ext", label, type: "", state: "unknown", color: "#cecece", reach: [], remain: 100 }] });
    const order = { ams: 0, rack: 0, tool: 0, ht: 1, ext: 2 }, list = [...units.values()].sort((a, b) => order[a.kind] - order[b.kind]);
    list.forEach((unit) => { if (unit.kind === "ext") unit.slots.sort((a, b) => a.place - b.place); });
    const slots = list.flatMap((unit) => unit.slots), heads = slots.some((s) => s.kind === "tool");
    return {
      units: list, slots, switched, direct, dual, heads, rack: direct ? [] : rack, places: direct ? rack : [], nozzles: ((holds || {}).nozzles || []).filter((n) => n.source !== "default"),
      moves: heads ? !!loaded.tool_map : true, tells: heads ? !!loaded.tool_map : slots.some((s) => s.told), refill: loaded.auto_refill,
    };
  }

  // Why a slot can't print a filament, in OrcaSlicer's words where it has them, or "". With `free` (Send to hub, with a hub
  // that takes it) what is in the slot is the person's business: the plate prints with the settings it was sliced with.
  function why(have, need, slot) {
    const type = (need.type || "").toUpperCase();
    if (slot.kind === "ext" && have.switched) return "External spools are not supported since Filament Track Switch has been installed. If you want to use an external spool, please uninstall it.";
    if (slot.kind === "tool" && !have.moves && slot.tray_id !== need.slot - 1) return `This printer prints filament ${need.slot} on toolhead ${need.slot}.`;
    if (slot.state === "empty") return "Cannot select: No filament loaded in current slot.";
    if (slot.state === "unknown" && !(need.free && (slot.kind === "ext" || !slot.told || slot.exists))) return `Cannot select: the slot is empty or undefined. If you want to use this slot, you can install ${need.type} and change slot information on the hub.`;
    if (!need.any && !need.free && !sameType(slot.type, type)) return `Cannot select: the filament type(${slot.type}) does not match with the filament type(${need.type}) in the slicing file.`;
    if (slot.kind !== "tool" && need.nozzle !== undefined && slot.reach.length && !slot.reach.includes(need.nozzle)) return `Cannot select: this slot feeds the ${need.nozzle ? "right" : "left"} nozzle, and the filament was sliced for the ${need.nozzle ? "left" : "right"} one.`;
    const nozzle = slot.kind === "tool" ? have.nozzles.find((n) => n.extruder_index === slot.tray_id) : slot.place ? have.places.find((n) => n.id === 15 + slot.place) : null;
    if (nozzle && nozzle.diameter_mm && !fits(nozzle, need)) return `Cannot select: its hotend is ${words(nozzle)}, and the filament was sliced for ${words({ diameter_mm: need.size, volume_type: need.flow })}.`;
    return "";
  }

  // OrcaSlicer's match (DevMappingUtil::ams_filament_mapping): the closest color of the same type, the closest pair first,
  // each spool once and an exact color as often as it's asked for. Filaments left over share the closest spool. With near
  // (the sync), a filament shares a closer spool too when no free one is that near to its color: red doesn't turn black.
  // By itself it takes the same type, or one alike when there is none; `open` is all that can be picked by hand.
  function match(have, needs, picked, share, near) {
    const rows = needs.map((need) => {
      const open = have.slots.filter((s) => !why(have, need, s)), at = open.find((s) => s.id === (picked || {})[need.slot]);
      const type = (need.type || "").toUpperCase(), same = open.filter((s) => need.any || sameType(s.type, type));
      return { need, open, own: same.length ? same : open.filter((s) => alike(s.type, type)), at, picked: !!at, off: (s) => far(s.color, color(need.color)) };
    });
    const taken = new Set(rows.filter((row) => row.at).map((row) => row.at.id));
    const lost = (row) => near !== undefined && !row.own.some((s) => !taken.has(s.id) && row.off(s) <= near);
    for (;;) {
      let best = null;
      for (const row of rows) if (!row.at) for (const s of row.own) {
        const off = row.off(s);
        if ((!taken.has(s.id) || (share && (off === 0 || lost(row)))) && (!best || off < best.off)) best = { row, s, off };
      }
      if (!best) break;
      best.row.at = best.s;
      taken.add(best.s.id);
    }
    if (share) for (const row of rows) if (!row.at) row.at = [...row.own].sort((a, b) => row.off(a) - row.off(b))[0];
    return rows;
  }

  // Where the hotends of an H2C's rack go, as the farm gives them out: what was picked, else one that holds the color, else
  // the first that fits. {group: place 1 to 6}
  function rackPlan(have, rows, picked) {
    const plan = {}, groups = new Map(), at = (place) => have.rack.find((n) => n.id === 15 + place);
    rows.forEach(({ need }) => { if (need.nozzle === 0 && (need.group || []).length && !groups.has(need.group[0])) groups.set(need.group[0], need); });
    const ids = [...groups.keys()].sort((a, b) => a - b), taken = () => Object.values(plan);
    ids.forEach((id) => { const place = (picked || {})[id]; if (place && at(place) && fits(at(place), groups.get(id)) && !taken().includes(place)) plan[id] = place; });
    ids.forEach((id) => {
      if (plan[id]) return;
      const open = [1, 2, 3, 4, 5, 6].filter((place) => !taken().includes(place) && at(place) && at(place).diameter_mm && fits(at(place), groups.get(id)));
      plan[id] = open.find((place) => tidy(at(place).filament_color).toLowerCase() === color(groups.get(id).color).toLowerCase()) || open[0];
    });
    return plan;
  }
  function hotend(have, row, plan) {
    const { need, at } = row;
    if (have.direct) return at && at.place ? `R${at.place}` : "?";
    if (have.rack.length) return need.nozzle === 1 ? "L" : need.nozzle === 0 ? plan[(need.group || [])[0]] ? String(plan[need.group[0]]) : have.nozzles.some((n) => n.extruder_index === 0 && fits(n, need)) ? "R" : "?" : "?";
    return have.dual && have.switched && need.nozzle !== undefined ? need.nozzle ? "L" : "R" : "";
  }

  const svg = (box, inside, more) => { const holder = document.createElement("span"); holder.className = "art"; holder.innerHTML = `<svg viewBox="0 0 ${box}" ${more || ""} aria-hidden="true">${inside}</svg>`; return holder; };
  const spool = (c) => svg("22 24", `<ellipse cx="16.8" cy="12" rx="3" ry="10.2" fill="#fff" stroke="#6b6b6b"/><rect x="5.5" y="4.4" width="11.3" height="15.2" fill="${c}"/><ellipse cx="16.8" cy="12" rx="1.7" ry="7.6" fill="${c}"/><ellipse cx="5.5" cy="12" rx="3" ry="10.2" fill="#fff" stroke="#6b6b6b"/><ellipse cx="5" cy="12" rx=".6" ry="1.6" fill="#6b6b6b"/>`, 'width="22" height="24"');
  const nozzleArt = '<path fill="#c2c2c2" d="M.4 0h13.2v9.9H.4z"/><path fill="#858585" d="M.4 4.4h13.2v1.1H.4zM.4 6.6h13.2v1.1H.4z"/><path fill="#a3a3a3" d="M3.7 9.9h6.6v6.6H3.7zM5.9 19.8h2.2l-.6 2.2h-.9z"/><path fill="#dbdbdb" d="M2.6 1.1h2.2v2.2H2.6zM9.2 1.1h2.2v2.2H9.2z"/><path fill="#d9d9d9" d="M2.6 17.6h8.8l-.9-2.2h-7z"/><path fill="#c2c2c2" d="M2.6 17.6h8.8l-2.5 2.2H5.4z"/>';
  const bigNozzle = (c, off) => svg("20 46", `<g opacity="${off ? .35 : 1}"><path fill="#c2c2c2" d="M0 0h20v14.6H0z"/><path fill="#858585" d="M0 5.3h20v.6H0zM0 7.5h20v.6H0zM0 9.6h20v.6H0zM0 11.8h20v.6H0zM0 14h20v.6H0z"/><path fill="#a3a3a3" d="M5.7 14.6h8.6v20.8H5.7z"/><path fill="${c || "#a3a3a3"}" d="M9.1 14.6h1.8v20.8H9.1z"/><path fill="#dbdbdb" d="M4.6 1.9h2.3v2.5H4.6zM13.1 1.9h2.3v2.5h-2.3z"/><path fill="#5c5c5c" d="M8.9 43.2h2.2l-.6 2.5h-1z"/><path fill="#d9d9d9" d="M4.6 39.8h10.8l-1.1-4.4H5.7z"/><path fill="#c2c2c2" d="M4.6 39.8h10.8l-3.1 3.4H8z"/></g>`, 'width="20" height="46"');

  // One filament of the plate: its color and type, the spool it prints from, and the hotend where that is a choice.
  function tile(have, row, plan, open, on) {
    const c = color(row.need.color), at = row.at, nozzle = have ? hotend(have, row, plan) : "";
    const says = at ? `${row.need.type} prints from ${at.label}, ${at.type || "a spool the printer has no name for"}${at.name ? " " + at.name : ""}` : have ? `Nothing picked for ${row.need.type}` : row.need.type;
    return el("button.fil" + (on ? ".on" : "") + (have && !at ? ".open" : have && differs(row) ? ".other" : ""), { type: "button", "aria-label": says, title: says, "aria-haspopup": "dialog", disabled: !have, onclick: open },
      el("span.fil-type", { style: `background:${c};color:${ink(c)}` }, row.need.type),
      have ? el("span.fil-row", {}, spool(at ? at.color : "#cecece"), el("b" + (at && at.label.length > 3 ? ".long" : ""), {}, at ? at.label : "-"), svg("8 5", '<path d="M.7.7 4 4 7.3.7" fill="none" stroke="currentColor" stroke-width="1.3"/>', 'width="8" height="5"')) : null,
      nozzle ? el("span.fil-row.fil-hot", {}, svg("14 22", nozzleArt, 'width="14" height="22"'), el("b", {}, nozzle)) : null);
  }

  function unitBox(have, row, unit, choose) {
    return el("div.unit" + (unit.slots.length === 1 ? ".one" : ""), {},
      el("div.unit-slots", {}, ...unit.slots.map((s) => {
        const no = why(have, row.need, s), on = row.at === s, c = no ? "#eeeeee" : s.color;
        const about = [s.label, s.type, s.name, s.left ? `${Math.round(s.left)} g left` : ""].filter(Boolean).join(", ");
        return el("button.slot" + (no ? ".no" : ""), { type: "button", "aria-disabled": !!no, "aria-pressed": on, title: no || (row.need.free && !sameType(s.type, (row.need.type || "").toUpperCase()) ? `${about}. Sliced for ${row.need.type}: it prints with the plate's own settings.` : about), "aria-label": no ? `${about}. ${no}` : about, onclick: () => { if (!no) choose(s); } },
          s.kind === "ext" || s.kind === "tool" ? null : el("span.remain", {}, s.type ? el("i", { style: `width:${s.remain}%;background:${s.color}` }) : null),
          el("span.body", { style: `background:${c};color:${no ? "#c4c4c4" : ink(c)}` }, el("b", {}, s.label), el("span", {}, s.state === "filled" ? s.type : s.state === "unknown" ? "?" : "-")),
          on ? el("span.tick", {}, svg("12 10", '<path d="M1.5 5 5 8.2 10.5 1.8" fill="none" stroke="#fff" stroke-width="1.8"/>', 'width="12" height="10"')) : null);
      })), el("div.unit-name", {}, unit.title));
  }

  // OrcaSlicer's window under a tile: the units on the left, and the hotends of an H2C beside them.
  let closing = null;
  const close = () => { if (closing) closing(); };
  function popup(anchor, have, row, plan, { choose, choosePlace, done, keep }) {
    close();
    const { need } = row, sided = have.dual && !have.switched && need.nozzle !== undefined, side = need.nozzle ? "left" : "right";
    const reaches = (unit) => !sided || unit.slots.some((s) => !s.reach.length || s.reach.includes(need.nozzle));
    const units = have.units.filter(reaches), inside = (ext) => units.filter((u) => (u.kind === "ext") === ext);
    const boxes = (list) => el("div.units", {}, ...list.map((u) => unitBox(have, row, u, (s) => { choose(s); close(); })));
    const part = (title, list) => list.length ? [el("div.part", {}, title), boxes(list)] : [];
    const racked = have.rack.length > 0 && need.nozzle !== undefined, gid = (need.group || [])[0], place = plan[gid];
    const nozzle = (id, label, own, taken) => {
      const empty = !own || !own.diameter_mm, can = !empty && need.nozzle === 0 && id && (need.group || []).length === 1 && fits(own, need), on = id ? place === id : (need.nozzle === 1) === (label === "L") && !place;
      return el("button.hot" + (can ? "" : ".no") + (on && !empty ? ".on" : ""), { type: "button", "aria-disabled": !can, "aria-pressed": !!on,
        title: empty ? "" : can ? taken ? "Another filament of this plate uses it. Picking it moves that one." : "" : `Cannot select: it's ${words(own)}, and the filament was sliced for ${words({ diameter_mm: need.size, volume_type: need.flow })} on the ${side} side.`,
        onclick: () => { if (can) { choosePlace(gid, id); close(); } } },
        el("span.hot-id", {}, label), bigNozzle(own && tidy(own.filament_color), empty), el("span", {}, empty ? "Empty" : `${own.diameter_mm} mm`), el("span", {}, empty ? "" : own.volume_type || "Standard"));
    };
    const at = (n) => have.rack.find((x) => x.id === 15 + n), head = (i) => { const n = have.nozzles.find((x) => x.extruder_index === i); return n && { ...n, filament_color: (n.live || {}).filament_color }; };
    const notes = [];
    if (have.switched) notes.push("External spools are not supported since Filament Track Switch has been installed. If you want to use an external spool, please uninstall it.");
    if (have.heads && !have.moves) notes.push("This printer prints each filament on the toolhead with its number. Put the spools where the plate has them, or change the order in Prepare.");
    if (have.direct) notes.push("Each slot feeds the hotend with its number, so the spool picks the hotend.");
    if (!have.tells && !have.heads) notes.push("This printer doesn't report its filament. The spool shown is the one your hub has on it.");
    const box = el("div.pop", { role: "dialog", "aria-label": "Filament" },
      el("div.pop-title", {}, sided ? `Please select the filament installed on the ${side} nozzle.` : "Please select the filament."),
      el("div.pop-in", {}, el("div", {}, ...(have.switched ? [boxes(units)] : [...part(have.heads ? "Toolheads" : sided ? need.nozzle ? "Left AMS" : "Right AMS" : "AMS", inside(false)), ...part("External", inside(true))]),
        units.length ? null : el("p.muted", {}, `Nothing feeds the ${side} nozzle.`),
        notes.length ? el("div.pop-note", {}, el("b", {}, "Note:"), ...notes.map((t, i) => el("div.warn", {}, notes.length > 1 ? `${i + 1}. ${t}` : t))) : null,
        keep ? el("button.plain", { type: "button", onclick: () => { keep(); close(); } }, "Keep the filament it has") : null),
        racked ? el("div", {}, el("div.part", {}, "Hotend Rack"), el("div.hots", {}, ...[1, 3, 5, 2, 4, 6].map((n) => nozzle(n, String(n), at(n), Object.entries(plan).some(([g, p]) => p === n && Number(g) !== gid)))),
          el("div.part", {}, "ToolHead"), el("div.hots", {}, nozzle(0, "L", head(1)), nozzle(0, "R", head(0)))) : null));
    hang(box, anchor, done);
    (box.querySelector(".slot[aria-pressed=true]") || box.querySelector(".slot:not(.no)") || box).focus?.();
  }

  // Puts a window under what was pressed, until someone presses beside it or Escape.
  function hang(box, anchor, done) {
    close();
    document.body.append(box);
    const put = () => {
      const a = anchor().getBoundingClientRect(), w = box.offsetWidth, h = box.offsetHeight;
      box.style.left = Math.max(10, Math.min(a.left, innerWidth - w - 10)) + "px";
      box.style.top = Math.max(10, a.bottom + 4 + h <= innerHeight - 10 ? a.bottom + 4 : a.top - 4 - h >= 10 ? a.top - 4 - h : innerHeight - h - 10) + "px";
    };
    put();
    const away = (event) => { if (!box.contains(event.target)) close(); }, key = (event) => { if (event.key === "Escape") close(); };
    window.noEscape = true;
    setTimeout(() => addEventListener("pointerdown", away));
    addEventListener("keydown", key); addEventListener("resize", close);
    closing = () => { closing = null; box.remove(); removeEventListener("pointerdown", away); removeEventListener("keydown", key); removeEventListener("resize", close); setTimeout(() => { window.noEscape = !!closing; }); done(); };
    return put;
  }

  // Slots a printer goes on with by itself when one runs out: the same type and color.
  function refill(have) {
    if (have.refill !== true && have.refill !== false) return null;
    const alike = {};
    have.slots.filter((s) => s.state === "filled" && s.told && !(s.kind === "ext")).forEach((s) => { (alike[s.type + s.color.toLowerCase() + s.name] = alike[s.type + s.color.toLowerCase() + s.name] || []).push(s.label); });
    const sets = Object.values(alike).filter((set) => set.length > 1);
    const text = !have.refill ? "Auto Refill is off on this printer: it stops when a spool runs out." : sets.length ? `When one runs out, the printer goes on with the other: ${sets.map((set) => set.join(" and ")).join("; ")}.` : "The printer goes on with a spool alike when one runs out. No two of its spools are alike now.";
    return el("span.refill" + (have.refill ? "" : ".off"), { title: text }, "Auto Refill" + (have.refill ? "" : " off"));
  }

  // The Settings part. Names, order, choices and hints are OrcaSlicer's; which of them a printer has is in `offers`.
  const SETTINGS = [
    ["timelapse", "Timelapse", ""],
    ["bed_leveling", "Auto Bed Leveling", "This checks the flatness of heatbed. Leveling makes extruded height uniform.", "Automatic mode: Run a leveling check(about 10 seconds). Skip if surface is fine."],
    ["flow_cali", "Flow Dynamics Calibration", "This process determines the dynamic flow values to improve overall print quality.", "Automatic mode: Skip if the filament was calibrated recently."],
    ["nozzle_offset_cali", "Nozzle Offset Calibration", "Calibrate nozzle offsets to enhance print quality.", "Automatic mode: Check for calibration before printing. Skip if unnecessary."],
  ];
  const start = (offers, saved) => Object.fromEntries(Object.entries(offers || {}).map(([key, can]) => [key, can.includes((saved || {})[key]) ? saved[key] : can.includes("auto") ? "auto" : can.includes("on") ? "on" : can[0]]));
  const settings = (offers, values, change) => SETTINGS.filter(([key]) => (offers || {})[key]).map(([key, name, hint, auto]) => {
    const text = [hint, offers[key].includes("auto") ? auto : ""].filter(Boolean).join("\n");
    return el("div.set", {}, el("span.ask", { title: text, hidden: !text }, "?"), el("span.grow" + (text ? "" : ".flush"), {}, name),
      el("div.pick", { role: "radiogroup", "aria-label": name }, ...offers[key].map((v) => el("button" + (values[key] === v ? ".on" : ""), { type: "button", role: "radio", "aria-checked": values[key] === v, onclick: () => change(key, v) }, v[0].toUpperCase() + v.slice(1)))));
  });

  window.mapping = { bank, why, match, rackPlan, hotend, tile, popup, hang, close, refill, settings, start, far, sameType, alike, differs };
})();
