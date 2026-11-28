// Central ATS - YouTube pelo celular (carregado depois do aa.js, que tem o espelho do celular).
"use strict";

// ---------- YouTube do celular ----------
// Com o celular conectado, o YouTube abre no app do celular (espelhado na Central): é o app de verdade,
// mais leve para o PC. Os botões do lado da imagem mandam as teclas de mídia para o celular e a
// pesquisa (teclado da tela ou voz) abre os resultados no app.
const YT_PKG = "com.google.android.youtube";
let ytSrc = store.get("ytSrc", "phone");
$("set-yt-src").value = ytSrc;
$("set-yt-src").onchange = (e) => { ytSrc = e.target.value; store.set("ytSrc", ytSrc); };
const ytPhoneMode = () => ytSrc === "phone" && typeof AA !== "undefined" && AA.state === "conectado";

// Trocar na hora, pela própria tela do YouTube: do celular para o do PC (e de volta). Fica salvo, como a
// opção em Ajustes; o celular continua conectado para os outros apps.
function ytUseSrc(src) {
  if (CABIN) return;
  ytSrc = src;
  store.set("ytSrc", src);
  $("set-yt-src").value = src;
  show("youtube");
}
$("aa-yt-pc").onclick = () => ytUseSrc("pc");
document.querySelectorAll(".yt-to-phone").forEach((b) => (b.onclick = () => ytUseSrc("phone")));
// o botão "celular" só aparece com o celular conectado
setInterval(() => {
  const ok = typeof AA !== "undefined" && AA.state === "conectado";
  document.querySelectorAll(".yt-to-phone").forEach((b) => (b.hidden = !ok));
}, 1000);

// o teclado sai de dentro da tela do YouTube e fica por cima de qualquer tela
document.querySelector(".screen").appendChild($("yt-kb"));

const _setAaAppYt = setAaApp;
setAaApp = function (pkg) {
  _setAaAppYt(pkg);
  document.documentElement.classList.toggle("aa-yt", pkg === YT_PKG);
};
document.querySelectorAll("[data-aakey]").forEach((b) => (b.onclick = () => !CABIN && Native.send("aaKey", { name: b.dataset.aakey })));

const _showYtPhone = show;
show = function (view) {
  if (view === "youtube" && !CABIN && ytPhoneMode()) {
    if (AA.app !== YT_PKG) openAaApp(YT_PKG);
    return _showYtPhone("aa");
  }
  return _showYtPhone(view);
};

const _ytSearchPc = ytSearch;
ytSearch = function (q) {
  if (CABIN) return;
  q = String(q || "").trim();
  if (!q || !ytPhoneMode()) return _ytSearchPc(q);
  store.set("ytRecent", [q, ...store.get("ytRecent", []).filter((x) => x.toLowerCase() !== q.toLowerCase())].slice(0, 6));
  ytKbOpen(false);
  Native.send("aaUrl", { url: "https://www.youtube.com/results?search_query=" + encodeURIComponent(q), package: YT_PKG });
  setAaApp(YT_PKG);
  mirror("aaApp", { pkg: YT_PKG });
  _showYtPhone("aa");
};
