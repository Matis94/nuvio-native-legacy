/* The selected buffer row owns the inspector. Its choice list uses a draft
 * until OK, while the switches save immediately. */
static const struct { const char *label, *icon, *help; } ajBufferLinhas[UX_BUFFER_LINHAS] = {
  { "Buffer size", "aj_database",
    "How much video the app keeps ahead. Applies from the next video." },
  { "TV player connections", "aj_monitor",
    "HTTP downloads for the TV player. 2–4 use parallel downloads. With Automatic, they request a 64 MiB buffer." },
  { "DTS and Dolby Vision conversion connections", "aj_layers",
    "HTTP downloads for DTS, TrueHD and Dolby Vision conversion. 1 uses a continuous request. 2–4 download in parallel." },
  { "Buffer data", "aj_download",
    "Shows buffer information alongside the playback controls." },
  { "Playback HUD", "aj_monitor-play",
    "Shows video, audio, buffer, CPU and memory information during playback." },
  { "Green button shows HUD on screen", NULL,
    "Press the green button during playback to show or hide the Playback HUD." }
};

static void ajBufferValor(int op, int valor, char *texto, size_t cap) {
  if (op == AJ_BUFFER && valor > 0) snprintf(texto, cap, "%d MiB", 32 << valor);
  else if (op == AJ_BUFFER) snprintf(texto, cap, "Automatic");
  else if (uxBufferConexao(op)) snprintf(texto, cap, "%d", valor + 1);
  else snprintf(texto, cap, "%s", valor == 0 ? "On" : "Off");
}

static TxtLinha ajBufferTexto(const char *s, float w, int foco) {
  int cor = foco ? ajTinta() : 243;
  TxtLinha t = txt_linha(TXT_G26B, s, cor, cor, cor, 255);
  if (t.w <= w) return t;
  t = txt_linha(TXT_V2_24, s, cor, cor, cor, 255);
  if (t.w <= w) return t;
  return txt_linha_corta(TXT_G19M, s, cor, cor, cor, 255, w);
}

static void ajBufferComparar(int op, GfxRect r) {
  const float gap = 14.0f;
  float w = (r.w - gap) * 0.5f, h = fminf(w * 9.0f / 16.0f, r.h - 32.0f);
  char arte[sizeof uxDirArte + sizeof "/buffer-preview.jpg"];
  snprintf(arte, sizeof arte, "%s/buffer-preview.jpg", uxDirArte);
  for (int i = 0; i < 2; i++) {
    GfxRect frame = { r.x + i * (w + gap), r.y, w, h };
    gfx_cor(frame, 12.0f / h, 0.08f, 0.13f, 0.22f, 1);
    if (uxDirArte[0]) ajImg(arte, frame, 12.0f, 1);
    gfx_anel(frame, 12.0f / h, 1, 1, 1, 1, 0.30f);
    if (op == AJ_BUFFER_DADOS) {
      GfxRect bar = { frame.x + 8, frame.y + h - 40, w - 16, 32 };
      gfx_cor(bar, 0.16f, 0.02f, 0.04f, 0.07f, 0.9f);
      gfx_cor((GfxRect){ bar.x + 8, bar.y + 21, bar.w - 16, 3 }, 0, 0.54f, 0.66f, 0.74f, 0.6f);
      gfx_cor((GfxRect){ bar.x + 8, bar.y + 21, (bar.w - 16) * 0.4f, 3 }, 0, 0.43f, 0.82f, 0.97f, 1);
      if (i) txt_desenhar(ajTxtC(TXT_G14B, "Buffer: 8.0 s", bar.w - 16), bar.x + 8, bar.y + 1);
    } else if (i) {
      static const char *const dados[] = {
        "Video  3840×2160", "Audio  Dolby Atmos", "Buffer  8.0 s", "CPU  14%  ·  RAM  180 MB"
      };
      float pw = fminf(w - 16, 236.0f);
      float hh = h >= 124.0f ? 113.0f : 32.0f;
      GfxRect hud = { frame.x + 8, frame.y + 8, pw, hh };
      gfx_cor(hud, 7.0f / hud.h, 0.02f, 0.04f, 0.08f, 0.9f);
      txt_desenhar(ajTxtC(TXT_G16B, "Playback", pw - 16), hud.x + 8, hud.y + 5);
      if (h >= 124.0f)
        for (int j = 0; j < 4; j++)
          txt_desenhar(ajTxtC(TXT_G14B, dados[j], pw - 16), hud.x + 8, hud.y + 29 + j * 19);
    }
    TxtLinha state = ajTxt(TXT_V2_24, i ? "On" : "Off");
    txt_desenhar(state, frame.x + (w - state.w) * 0.5f, frame.y + h + 5);
  }
}

static void ajBufferOpcoes(GfxRect r, int op) {
  int salvo = uxValorAtual(op), n = nValores(op);
  float h = fminf(52.0f, r.h / n);
  for (int i = 0; i < n; i++) {
    GfxRect row = { r.x, r.y + i * h, r.w, h - 3.0f };
    int foco = uxBufferEscolhendo && i == uxPendente;
    if (foco) ajPilulaAcento(row, 10.0f, 1);
    else if (i == salvo) gfx_cor(row, 10.0f / row.h, 1, 1, 1, 0.09f);
    char valor[64];
    ajBufferValor(op, i, valor, sizeof valor);
    TxtLinha t = ajBufferTexto(valor, row.w - 62, foco);
    txt_desenhar_alpha(t, row.x + 14, row.y + (row.h - t.h) * 0.5f,
                       uxBufferEscolhendo || i == salvo ? 1 : 0.70f);
    if (i == salvo) {
      if (foco) ajIconeT("aj_check", row.x + row.w - 36, row.y + (row.h - 22) * 0.5f, 22, 1);
      else ajIcone("aj_check", row.x + row.w - 36, row.y + (row.h - 22) * 0.5f, 22, 1);
    }
    if (ajPontEditor && uxBufferEscolhendo)
      ponteiro_alvo(row.x, row.y, row.w, row.h, ajPontBufferValor, ajPontBufferSalvar, i, 0);
  }
}

static void ajBufferDiagrama(int linha, int valor, GfxRect r) {
  int op = uxBufferOps[linha];
  float mid = r.x + r.w * 0.5f;
  float mw = fminf(r.w * 0.53f, 260.0f), mx = mid - mw * 0.5f;
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor(r, 14.0f / r.h, 0, 0, 0, 0.23f);
  if (op == AJ_BUFFER) {
    ajIcone("aj_memory-stick", mid - 16, r.y + 8, 32, 0.92f);
    gfx_cor((GfxRect){mx, r.y + 48, mw, 7}, 0.5f, 1, 1, 1, 0.12f);
    float fracao = valor == 0 ? 0.5f : (float)(1 << valor) / 8.0f;
    gfx_cor((GfxRect){mx, r.y + 48, mw * fracao, 7}, 0.5f, ar, ag, ab, 1);
  } else {
    ajIcone("aj_cloud", mx - 48, r.y + 20, 32, 0.92f);
    ajIcone(ajBufferLinhas[linha].icon, mx + mw + 16, r.y + 20, 32, 0.92f);
    for (int i = 0; i < 4; i++) {
      GfxRect faixa = {mx, r.y + 16 + 12 * i, mw, 4};
      if (i <= valor) gfx_cor(faixa, 0.5f, ar, ag, ab, 1);
      else gfx_cor(faixa, 0.5f, 1, 1, 1, 0.12f);
    }
  }
  char texto[64];
  ajBufferValor(op, valor, texto, sizeof texto);
  TxtLinha t = ajTxt(TXT_G20B, texto);
  txt_desenhar(t, mid - t.w * 0.5f, r.y + 64);
}

static void ajBufferControle(float x, float y, int foco) {
  float tinta = foco ? ajTinta() / 255.0f : 0.95f;
  gfx_anel((GfxRect){x + 3, y - 19, 22, 38}, 0.21f, 2.0f, tinta, tinta, tinta, 1);
  for (int i = 0; i < 4; i++)
    gfx_cor((GfxRect){x + 8 + (i % 2) * 8, y - 10 + (i / 2) * 7, 4, 4},
            0.5f, tinta, tinta, tinta, 1);
  gfx_cor((GfxRect){x + 10, y + 5, 8, 8}, 0.5f, 0.31f, 0.91f, 0.42f, 1);
}

static void ajBufferInspetor(GfxRect r) {
  const int linha = uxBufferLinha, op = uxBufferOps[linha];
  const float pad = 22.0f;
  float x = r.x + pad, y = r.y + pad, w = r.w - 2 * pad, fim = r.y + r.h - pad;
  int escolher = !ehInterruptor(op);
  if (escolher && r.h >= 390.0f) {
    int atual = uxBufferEscolhendo ? uxPendente : uxValorAtual(op);
    ajBufferDiagrama(linha, atual, (GfxRect){x, y, w, 92});
    y += 104.0f;
  }
  y += ajBloco(TXT_V2_36B, ajBufferLinhas[linha].label, x, y, w, 41.0f, 1, 3) + 10;
  if (!escolher) {
    float h = fminf((w - 14.0f) * 9.0f / 32.0f + 32.0f, fim - y - 100.0f);
    if (h >= 100.0f) {
      ajBufferComparar(op, (GfxRect){x, y, w, h});
      y += h + 16.0f;
    }
  }
  y += ajBloco(TXT_V2_24, ajBufferLinhas[linha].help, x, y, w, 30.0f, 0.8f, 3) + 12;
  if (escolher && fim - y >= 80.0f)
    ajBufferOpcoes((GfxRect){x, y, w, fim - y}, op);
}

static void aj2EditorBuffer(GfxRect m) {
  const float pad = 28.0f, gap = 16.0f;
  float x = m.x + pad, y = m.y + pad, w = m.w - 2 * pad;
  float h = aj2EditorBase(m) - y - 68.0f;
  int lado = !ajRetrato() || w >= 960.0f, n = 0, pos = 0;
  for (int i = 0; i < UX_BUFFER_LINHAS; i++) n += uxBufferLinhaVisivel(i);

  TxtLinha titulo = ajTxtC(TXT_V2_TIT, "Buffer settings", w);
  txt_desenhar(titulo, x, y);
  y += 68.0f;
  float lh = lado ? h : fminf(n * 54.0f, h * 0.45f);
  float lw = lado ? (w - gap) * 0.57f : w;
  GfxRect lista = {x, y, lw, lh};
  GfxRect inspetor = lado ? (GfxRect){x + lw + gap, y, w - lw - gap, h}
                          : (GfxRect){x, y + lh + gap, w, h - lh - gap};
  gfx_cor(lista, 18.0f / lista.h, 0.067f, 0.10f, 0.14f, 0.97f);
  gfx_anel(lista, 18.0f / lista.h, 1, 1, 1, 1, 0.14f);
  gfx_cor(inspetor, 18.0f / inspetor.h, 0.067f, 0.10f, 0.14f, 0.97f);
  gfx_anel(inspetor, 18.0f / inspetor.h, 1, 1, 1, 1, 0.14f);
  for (int i = 0; i < UX_BUFFER_LINHAS; i++) {
    if (!uxBufferLinhaVisivel(i)) continue;
    int op = uxBufferOps[i], ativo = i == uxBufferLinha && !uxRodape;
    int foco = ativo && !uxBufferEscolhendo;
    float passo = lh / n;
    GfxRect row = {x + 4, y + pos * passo + 3, lw - 8, passo - 6};
    pos++;
    if (foco) ajPilulaAcento(row, 12.0f, 1);
    else if (ativo) gfx_cor(row, 12.0f / row.h, 1, 1, 1, 0.10f);
    if (pos < n) gfx_cor((GfxRect){x + 16, y + pos * passo, lw - 32, 1}, 0, 1, 1, 1, 0.11f);

    float cy = row.y + row.h * 0.5f;
    const char *icon = ajBufferLinhas[i].icon;
    if (op == AJ_PLAYBACK_HUD_GREEN) ajBufferControle(row.x + 16, cy, foco);
    else if (foco) ajIconeT(icon, row.x + 16, cy - 14, 28, 1);
    else ajIcone(icon, row.x + 16, cy - 14, 28, 0.88f);

    char valor[64];
    if (uxBufferConexao(op)) snprintf(valor, sizeof valor, "%d", uxValorAtual(op) + 1);
    else ajBufferValor(op, uxValorAtual(op), valor, sizeof valor);
    TxtLinha v = foco ? ajTxtT(TXT_V2_24, valor) : ajTxt(TXT_V2_24, valor);
    TxtLinha t = ajBufferTexto(ajBufferLinhas[i].label, row.w - v.w - 94.0f, foco);
    txt_desenhar(t, row.x + 58, cy - t.h * 0.5f);
    txt_desenhar_alpha(v, row.x + row.w - 18 - v.w, cy - v.h * 0.5f, foco ? 1 : 0.82f);
    if (ajPontEditor && !uxBufferEscolhendo)
      ponteiro_alvo(row.x, row.y, row.w, row.h, ajPontBufferLinha, ajPontBufferAtivar, i, 0);
  }
  ajBufferInspetor(inspetor);
  AjDica dicas[] = {
    { "↑ ↓", "Escolher" }, { "OK", uxBufferEscolhendo ? "Confirmar" : "Selecionar" }, { "Voltar", uxBufferEscolhendo ? "Cancelar" : "Fechar" }
  };
  aj2RodapeEditor(m, m.w - 104.0f, dicas, 3);
}
