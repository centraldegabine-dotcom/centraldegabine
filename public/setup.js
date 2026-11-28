// Central ATS - Ajustes > Instalação: o que está instalado em cada jogo, e instalar/atualizar com um clique.
// Ao abrir a Central, avisa se algum jogo está sem os plugins desta versão (depois de atualizar a Central
// ou de o jogo apagar a pasta de plugins numa verificação de arquivos da Steam).
"use strict";

(() => {
  const t = (s) => s;  // os textos são traduzidos na página pelo i18n.js
  if (CABIN || !Native.on) {
    const list = $("setup-list");
    if (list) list.innerHTML = `<p class="hint">${t("A instalação nos jogos funciona no app da Central (CentralATS.exe).")}</p>`;
    return;
  }
  let warned = false;
  const busy = new Set();
  const label = {
    plugins: { ok: "Plugins em dia", velho: "Plugins de outra versão", falta: "Sem os plugins" },
    mod: { ok: "Mod da tela em dia", velho: "Mod da tela de outra versão", falta: "Sem o mod da tela" },
  };
  const chip = (txt, good) => `<span class="setup-chip ${good ? "ok" : "warn"}">${t(txt)}</span>`;
  const esc = (s) => String(s).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);

  function render(m) {
    const list = $("setup-list");
    if (!m.payload) {
      list.innerHTML = `<p class="hint">${t("Esta Central veio sem os arquivos do jogo. Instale de novo pelo instalador da Central.")}</p>`;
      return;
    }
    if (!m.games.length) {
      list.innerHTML = `<p class="hint">${t("Não achei o American Truck Simulator nem o Euro Truck Simulator 2.")}</p>`;
      return;
    }
    list.innerHTML = m.games
      .map((g) => {
        const todo = g.plugins !== "ok" || g.mod !== "ok";
        const action = busy.has(g.dir) ? t("Instalando…") : todo ? (g.plugins === "falta" ? t("Instalar") : t("Atualizar")) : t("Reinstalar");
        const active =
          g.mod === "falta" ? "" : g.modActive === "sim" ? chip("Mod ativado no jogo", true) : g.modActive === "nao" ? chip("Ative o mod no jogo", false) : "";
        return `<div class="setup-game${todo ? " todo" : ""}">
          <div class="setup-head"><b>${esc(g.name)}</b><span class="small">${g.version ? esc(g.version) : ""}</span></div>
          <div class="small setup-dir">${esc(g.dir)}</div>
          <div class="setup-chips">${chip(label.plugins[g.plugins], g.plugins === "ok")}${chip(label.mod[g.mod], g.mod === "ok")}${active}
            ${g.running ? chip("Jogo aberto: feche para instalar", false) : ""}</div>
          <button type="button" class="pill-btn${todo ? "" : " ghost"}" data-dir="${esc(g.dir)}" ${g.running || busy.has(g.dir) ? "disabled" : ""}>${action}</button>
        </div>`;
      })
      .join("");
    list.querySelectorAll("button[data-dir]").forEach((b) =>
      b.addEventListener("click", () => {
        busy.add(b.dataset.dir);
        b.disabled = true;
        b.textContent = t("Instalando…");
        Native.send("setupInstall", { dir: b.dataset.dir });
      }),
    );
    // aviso ao abrir: algum jogo precisa dos plugins desta Central
    const need = m.games.filter((g) => g.plugins !== "ok");
    if (!warned && need.length) {
      warned = true;
      notify({
        icon: "⇩",
        color: "#0b57d0",
        title: t("Atualize a Central no jogo"),
        body: need.map((g) => g.name).join(", ") + " — " + t("Ajustes > Instalação"),
        actions: [{ label: t("Abrir"), run: () => openSetup() }],
      });
    }
  }

  function openSetup() {
    show("settings");
    document.querySelector('#cfg-nav button[data-pane="setup"]')?.click();
  }

  Native.listen("setup", render);
  Native.listen("setupDone", (m) => {
    busy.delete(m.dir);
    if (m.error) notify({ icon: "⚠", title: t("Não deu para instalar"), body: m.error });
    else notify({ icon: "✅", title: t("Instalado no jogo"), body: t("Abra o jogo. Na primeira vez ele avisa dos plugins: clique em OK.") });
  });
  $("setup-rescan").onclick = () => Native.send("setupScan");
  // procura ao abrir a Central e sempre que abrir esta parte dos Ajustes (o jogo pode ter sido fechado)
  document.querySelector('#cfg-nav button[data-pane="setup"]')?.addEventListener("click", () => Native.send("setupScan"));
  setTimeout(() => Native.send("setupScan"), 4000);

  // ---------- versão e atualização: o app só avisa, quem baixa é o jogador ----------
  const versionEl = $("update-version");
  const checkBtn = $("update-check");
  const updateBox = $("update-box");
  let updateInfo = null;
  let checking = false;

  function paintUpdate() {
    checkBtn.disabled = checking;
    checkBtn.textContent = checking ? t("Verificando…") : t("Verificar atualização");
    if (!updateInfo) {
      updateBox.innerHTML = "";
      return;
    }
    updateBox.innerHTML = `<div class="setup-game todo">
      <div class="setup-head"><b>${esc(t("Nova versão disponível"))} ${esc(updateInfo.version)}</b></div>
      <div class="small">${esc(updateInfo.notes || "")}</div>
      <button type="button" class="pill-btn" id="update-open">${esc(t("Baixar"))}</button>
    </div>`;
    $("update-open").onclick = () => Native.send("openExternal", { url: updateInfo.url });
  }

  Native.listen("hello", (m) => {
    if (versionEl && m.version) versionEl.textContent = m.version;
  });
  Native.listen("update", (m) => {
    checking = false;
    if (m.state === "available") {
      updateInfo = { version: m.version, url: m.url, notes: m.notes };
      notify({
        icon: "⬆",
        title: t("Nova versão disponível"),
        body: m.version,
        actions: [{ label: t("Baixar"), run: () => Native.send("openExternal", { url: m.url }) }],
      });
    } else {
      updateInfo = null;
      if (m.state === "ok")
        notify({ icon: "✅", title: t("Você está na versão mais nova"), body: m.version || "" });
      else notify({ icon: "⚠", title: t("Não consegui verificar agora"), body: t("Confira a conexão e tente de novo.") });
    }
    paintUpdate();
  });
  checkBtn.onclick = () => {
    checking = true;
    paintUpdate();
    Native.send("updateCheck");
  };
  paintUpdate();
})();
