// Central de Cabine - busca de destino no mapa (cidade, empresa ou posto) e atalho do posto mais
// próximo. A rota é a da Central (o GPS do jogo não pode ser programado pelo SDK); a tela da cabine
// mostra as manobras. O destino escolhido no PC é espelhado para a cabine pelo app.
"use strict";

(() => {
  const input = document.getElementById("map-search");
  const list = document.getElementById("map-search-list");
  const gasBtn = document.getElementById("map-gas");
  const clearBtn = document.getElementById("map-dest-clear");
  if (!input || !list) return;

  function updateClear() {
    if (clearBtn) clearBtn.hidden = !GameMap.manualDest;
  }

  // desiste do destino escolhido (busca errada, posto, etc.): volta para a entrega / rota normal
  function clearDest() {
    GameMap.manualDest = null;
    GameMap.route = null;
    updateClear();
    if (!CABIN && Native.on) Native.send("dest", { clear: true });
    if (typeof notify === "function") notify({ icon: "✕", title: "Rota cancelada", body: "Voltou para a entrega." });
  }
  window.clearDest = clearDest;

  const norm = (s) =>
    String(s || "")
      .normalize("NFD")
      .replace(/[\u0300-\u036f]/g, "")
      .toLowerCase()
      .trim();

  function truckPlacement() {
    return (lastShownT && lastShownT.truck && lastShownT.truck.placement) || null;
  }

  function nearestGas() {
    if (!Places.ready) return null;
    const pl = truckPlacement();
    let best = null;
    let bd = Infinity;
    for (const p of Places.list) {
      if (p.kind !== "gas") continue;
      const d = pl ? (p.x - pl.x) ** 2 + (p.z - pl.z) ** 2 : 0;
      if (d < bd) {
        bd = d;
        best = p;
      }
    }
    return best;
  }

  function goTo(x, z, name) {
    if (!isFinite(x) || !isFinite(z)) return;
    GameMap.manualDest = { name: name || "Destino", x, z };
    GameMap.route = null; // recalcula no próximo quadro
    if (typeof show === "function") show("map");
    updateClear();
    if (typeof notify === "function")
      notify({
        icon: "🧭",
        title: "Rota para " + (name || "destino"),
        body: "A Central mostra o caminho na tela da cabine.",
        actions: [{ label: "Cancelar rota", run: () => clearDest() }],
      });
    if (!CABIN && Native.on) Native.send("dest", { x, z, name: name || "Destino" });
    input.value = "";
    list.hidden = true;
  }

  // usado pelo aviso de combustível baixo ("Ir ao posto mais próximo")
  window.goNearestFuel = function () {
    const g = nearestGas();
    if (!g) {
      if (typeof notify === "function")
        notify({ icon: "⚠", title: "Mapa da Central ainda não carregado", body: "Gere o mapa em Ajustes → Navegação." });
      return;
    }
    goTo(g.x, g.z, "Posto mais próximo");
  };

  function search(q) {
    const n = norm(q);
    if (!n) return [];
    const out = [];
    const push = (x, z, name, sub) => {
      if (out.length < 10 && !out.some((r) => r.name === name && r.x === x && r.z === z)) out.push({ x, z, name, sub });
    };
    if (GameMap.ready) {
      for (const c of GameMap.cities) if (norm(c.name).includes(n)) push(c.x, c.z, c.name, "Cidade");
      for (const c of GameMap.companies)
        if (norm(c.name).includes(n) || norm(c.city).includes(n)) push(c.x, c.z, c.name, (c.city ? c.city + " · " : "") + "empresa");
    }
    if (Places.ready && /posto|gas|fuel|abastec/.test(n)) {
      const pl = truckPlacement();
      const gas = Places.list.filter((p) => p.kind === "gas");
      if (pl) gas.sort((a, b) => (a.x - pl.x) ** 2 + (a.z - pl.z) ** 2 - ((b.x - pl.x) ** 2 + (b.z - pl.z) ** 2));
      for (const g of gas.slice(0, 5)) {
        const d = pl ? fmtDist(Math.hypot(g.x - pl.x, g.z - pl.z), imperialNow()) : "";
        push(g.x, g.z, "Posto" + (d ? " a " + d : ""), "Posto");
      }
    }
    return out;
  }

  function render() {
    const res = search(input.value);
    if (!res.length) {
      list.hidden = true;
      list.innerHTML = "";
      return;
    }
    list.innerHTML = "";
    res.forEach((r) => {
      const b = document.createElement("button");
      b.type = "button";
      b.className = "ms-item";
      const name = document.createElement("b");
      name.textContent = r.name;
      const sub = document.createElement("span");
      sub.textContent = r.sub || "";
      b.append(name, sub);
      b.onclick = () => goTo(r.x, r.z, r.name);
      list.appendChild(b);
    });
    list.hidden = false;
  }

  input.addEventListener("input", render);
  input.addEventListener("focus", render);
  input.addEventListener("keydown", (e) => {
    if (e.key === "Enter") {
      const res = search(input.value);
      if (res.length) goTo(res[0].x, res[0].z, res[0].name);
    } else if (e.key === "Escape") {
      list.hidden = true;
      input.blur();
    }
  });
  document.addEventListener("click", (e) => {
    if (!list.hidden && !list.contains(e.target) && e.target !== input) list.hidden = true;
  });

  // a Central principal manda o destino escolhido no PC para a tela da cabine (e o cancelar)
  if (typeof Native !== "undefined")
    Native.listen("dest", (m) => {
      if (!m) return;
      if (m.clear) {
        GameMap.manualDest = null;
        GameMap.route = null;
        updateClear();
      } else if (m.x != null && m.z != null) {
        GameMap.manualDest = { name: m.name || "Destino", x: m.x, z: m.z };
        GameMap.route = null;
        updateClear();
      }
    });

  if (gasBtn) gasBtn.onclick = () => window.goNearestFuel();
  if (clearBtn) clearBtn.onclick = clearDest;
  updateClear();
})();
