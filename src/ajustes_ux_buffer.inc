/* The selected buffer row owns the inspector. Its choice list uses a draft
 * until OK, while the switches save immediately. */
static const struct { const char *label, *icon, *help, *compactHelp; } ajBufferLinhas[UX_BUFFER_LINHAS] = {
  { "Tamanho do buffer", "aj_database",
    "Quanto vídeo o app mantém adiantado. Vale a partir do próximo vídeo.",
    "Quanto vídeo manter adiantado. Vale a partir do próximo vídeo." },
  { "Conexões do player da TV", "aj_monitor",
    "Downloads HTTP para o player da TV. De 2 a 4 conexões baixam em paralelo. Em Automático, pedem um buffer de 64 MiB.",
    "De 2 a 4 downloads HTTP em paralelo. Automático pede 64 MiB." },
  { "Conexões da conversão de DTS e Dolby Vision", "aj_layers",
    "Downloads HTTP para conversão de DTS, TrueHD e Dolby Vision. Uma conexão usa um pedido contínuo. De 2 a 4 baixam em paralelo.",
    "Um pedido HTTP contínuo. De 2 a 4 downloads em paralelo." },
  { "Dados do buffer", "aj_download",
    "Mostra dados do buffer junto aos controles de reprodução.", NULL },
  { "HUD de reprodução", "aj_monitor-play",
    "Mostra informações de vídeo, áudio, buffer, CPU e memória durante a reprodução.", NULL },
  { "Botão verde exibe o HUD", NULL,
    "Pressione o botão verde durante a reprodução para mostrar ou ocultar o HUD.", NULL }
};

static int ajBufferPresetMiB(int preset) {
  return 32 << (preset ? preset : 1);
}

static void ajBufferValor(int op, int valor, char *texto, size_t cap) {
  if (op == AJ_BUFFER && valor > 0) snprintf(texto, cap, "%d MiB", ajBufferPresetMiB(valor));
  else if (op == AJ_BUFFER) snprintf(texto, cap, "Automático");
  else if (uxBufferConexao(op)) snprintf(texto, cap, "%d", valor + 1);
  else snprintf(texto, cap, "%s", valor == 0 ? "Ligado" : "Desligado");
}

static TxtLinha ajBufferTexto(const char *s, float w) {
  TxtLinha t = ajTxt(TXT_G26B, s);
  if (t.w <= w) return t;
  t = ajTxt(TXT_V2_24, s);
  if (t.w <= w) return t;
  return ajTxtC(TXT_G19M, s, w);
}

static void ajBufferHudPreview(GfxRect frame) {
  static char cpuRam[48];
  static const struct { const char *label, *value; } rows[] = {
    { "Picture", "3840 × 2160" },
    { "HDR", "Dolby Vision" },
    { "Format", "HEVC" },
    { "Bitrate", "48.6 Mb/s" },
    { "Audio", "Dolby Atmos" },
    { "Buffer", "8.0 s" },
    { "CPU / RAM", cpuRam },
  };
  enum { count = sizeof rows / sizeof *rows };
  const float inset = 8.0f, pad = 8.0f, gap = 9.0f, rowGap = 2.0f;
  GfxRect hud = { frame.x + inset, frame.y + inset,
                  fminf(frame.w * 0.83f, frame.w - 2 * inset),
                  fminf(frame.h * 0.79f, frame.h - 2 * inset) };
  if (hud.w <= 0.0f || hud.h <= 0.0f) return;
  // Total RAM is stable. Read it once when opening either settings preview.
  if (!cpuRam[0]) {
    const long total = memlog_total_mb();
    if (total > 0) snprintf(cpuRam, sizeof cpuRam, "14%% · %ld MiB", total);
    else snprintf(cpuRam, sizeof cpuRam, "14%% · —");
  }
  gfx_cor(hud, 7.0f / hud.h, 0.05f, 0.065f, 0.09f, 0.92f);

  // The interface may enforce a minimum font size. Fit the drawn quads
  // inside the thumbnail without changing the text layer's raster scale.
  // Match the English labels in the playback HUD.
  i18n_pausar(1);
  float labelWidth = 0.0f, valueWidth = 0.0f, rowHeight = 18.0f;
  for (int i = 0; i < count; i++) {
    int labelHeight, valueHeight;
    labelWidth = fmaxf(labelWidth, txt_medir_linha(TXT_G14B, rows[i].label, &labelHeight));
    valueWidth = fmaxf(valueWidth, txt_medir_linha(TXT_G16B, rows[i].value, &valueHeight));
    rowHeight = fmaxf(rowHeight, fmaxf(labelHeight, valueHeight) + rowGap);
  }
  const float neededWidth = 2 * pad + labelWidth + gap + valueWidth;
  const float neededHeight = 2 * pad + count * rowHeight;
  const float scale = fminf(1.0f, fminf(hud.w / (neededWidth + 2.0f),
                                       hud.h / (neededHeight + 2.0f)));
  const float valueX = fminf(fmaxf((pad + labelWidth + gap) * scale, hud.w * 0.37f),
                             hud.w - (pad + valueWidth) * scale);
  const float top = hud.y + (hud.h - count * rowHeight * scale) * 0.5f;
  for (int i = 0; i < count; i++) {
    const float y = top + i * rowHeight * scale;
    TxtLinha label = txt_linha(TXT_G14B, rows[i].label, 205, 213, 226, 255);
    TxtLinha value = txt_linha(TXT_G16B, rows[i].value, 255, 255, 255, 255);
    txt_desenhar_escalado(label, hud.x + pad * scale, y + (rowHeight - label.h) * scale * 0.5f, scale);
    txt_desenhar_escalado(value, hud.x + valueX, y + (rowHeight - value.h) * scale * 0.5f, scale);
  }
  i18n_pausar(0);
}

static void ajBufferComparar(int op, GfxRect r) {
  const float gap = 14.0f;
  float w = (r.w - gap) * 0.5f, h = fminf(w * 9.0f / 16.0f, r.h - 32.0f);
  char arte[sizeof uxDirArte + sizeof "/buffer-preview.jpg"];
  snprintf(arte, sizeof arte, "%s/buffer-preview.jpg", uxDirArte);
  for (int i = 0; i < 2; i++) {
    GfxRect frame = { r.x + i * (w + gap), r.y, w, h };
    ajNeutro(frame, 12.0f, 0.05f, AJ_CHIP_SOL, 1);
    if (uxDirArte[0]) ajImg(arte, frame, 12.0f, 1);
    gfx_anel(frame, 12.0f / h, 1, 1, 1, 1, 0.30f);
    if (op == AJ_BUFFER_DADOS) {
      GfxRect bar = { frame.x + 8, frame.y + h - 40, w - 16, 32 };
      float ar, ag, ab;
      ajustes_acento(&ar, &ag, &ab);
      gfx_cor(bar, 0.16f, 0, 0, 0, 0.9f);
      gfx_cor((GfxRect){ bar.x + 8, bar.y + 21, bar.w - 16, 3 }, 0, 1, 1, 1, 0.26f);
      gfx_cor((GfxRect){ bar.x + 8, bar.y + 21, (bar.w - 16) * 0.4f, 3 }, 0, ar, ag, ab, 1);
      if (i) {
        const int mib = ajBufferPresetMiB(ajustes_buffer_preset());
        char buffer[96];
        snprintf(buffer, sizeof buffer, "Buffer: %d MiB", mib);
        i18n_pausar(1);
        TxtLinha t = ajTxt(TXT_G14B, buffer);
        i18n_pausar(0);
        // Match the HUD thumbnail's text density as the preview shrinks.
        const float scale = fminf(1.0f, fminf(h * 0.08f / fmaxf(1.0f, t.h),
                                              (bar.w - 16.0f) / fmaxf(1.0f, t.w)));
        txt_desenhar_escalado(t, bar.x + bar.w - 8 - t.w * scale,
                             bar.y + 19 - t.h * scale, scale);
      }
    } else if (i) {
      ajBufferHudPreview(frame);
    }
    TxtLinha state = ajTxt(TXT_V2_24, i ? "Ligado" : "Desligado");
    txt_desenhar(state, frame.x + (w - state.w) * 0.5f, frame.y + h + 5);
  }
}

static void ajBufferOpcoes(GfxRect r, int op) {
  int salvo = uxValorAtual(op), n = nValores(op);
  float h = fminf(52.0f, r.h / n);
  for (int i = 0; i < n; i++) {
    GfxRect row = { r.x, r.y + i * h, r.w, h - 3.0f };
    int foco = uxBufferEscolhendo && i == uxPendente;
    if (foco) ajFocoLinha(row, 10.0f, 1, 1);
    else if (i == salvo) gfx_anel(row, 10.0f / row.h, 1, 1, 1, 1, 0.12f);
    char valor[64];
    ajBufferValor(op, i, valor, sizeof valor);
    TxtLinha t = ajBufferTexto(valor, row.w - 62);
    txt_desenhar_alpha(t, row.x + 14, row.y + (row.h - t.h) * 0.5f,
                       uxBufferEscolhendo || i == salvo ? 1 : 0.70f);
    if (i == salvo)
      ajIcone("aj_check", row.x + row.w - 36, row.y + (row.h - 22) * 0.5f, 22, foco ? 1 : 0.75f);
    if (ajPontEditor && uxBufferEscolhendo)
      ponteiro_alvo(row.x, row.y, row.w, row.h, ajPontBufferValor, ajPontBufferSalvar, i, 0);
  }
}

static void ajBufferDiagrama(int linha, int valor, GfxRect r) {
  int op = uxBufferOps[linha], compacto = r.h < 92.0f;
  char texto[64];
  ajBufferValor(op, valor, texto, sizeof texto);
  TxtLinha t = ajTxt(TXT_G20B, texto);
  float area = compacto ? r.w - t.w - 24.0f : r.w;
  float mid = r.x + area * 0.5f;
  float mw = fminf(area * 0.53f, 260.0f), mx = mid - mw * 0.5f;
  float topo = compacto ? r.y + (r.h - 48.0f) * 0.5f : r.y;
  float escala = compacto ? 0.75f : 1.0f;
  float ar, ag, ab;
  ajustes_acento(&ar, &ag, &ab);
  gfx_cor(r, 14.0f / r.h, 0, 0, 0, 0.23f);
  if (op == AJ_BUFFER) {
    float lado = 32.0f * escala;
    ajIcone("aj_memory-stick", mid - lado * 0.5f, topo + 8.0f * escala, lado, 0.92f);
    float cy = topo + 48.0f * escala;
    gfx_cor((GfxRect){mx, cy, mw, 7}, 0.5f, 1, 1, 1, 0.12f);
    float fracao = valor == 0 ? 0.5f : (float)(1 << valor) / 8.0f;
    gfx_cor((GfxRect){mx, cy, mw * fracao, 7}, 0.5f, ar, ag, ab, 1);
  } else {
    float lado = 32.0f * escala, cy = topo + 20.0f * escala;
    ajIcone("aj_cloud", mx - 48.0f * escala, cy, lado, 0.92f);
    ajIcone(ajBufferLinhas[linha].icon, mx + mw + 16.0f * escala, cy, lado, 0.92f);
    for (int i = 0; i < 4; i++) {
      GfxRect faixa = {mx, topo + (16.0f + 12.0f * i) * escala, mw, 4};
      if (i <= valor) gfx_cor(faixa, 0.5f, ar, ag, ab, 1);
      else gfx_cor(faixa, 0.5f, 1, 1, 1, 0.12f);
    }
  }
  float tx = compacto ? r.x + r.w - t.w - 14.0f : mid - t.w * 0.5f;
  float ty = compacto ? r.y + (r.h - t.h) * 0.5f : r.y + 64.0f;
  txt_desenhar(t, tx, ty);
}

static void ajBufferControle(float x, float y, float alpha) {
  const float tinta = 0.95f;
  gfx_anel((GfxRect){x + 3, y - 19, 22, 38}, 0.21f, 2.0f, tinta, tinta, tinta, alpha);
  for (int i = 0; i < 4; i++)
    gfx_cor((GfxRect){x + 8 + (i % 2) * 8, y - 10 + (i / 2) * 7, 4, 4},
            0.5f, tinta, tinta, tinta, alpha);
  gfx_cor((GfxRect){x + 10, y + 5, 8, 8}, 0.5f, tinta, tinta, tinta, alpha);
}

static void ajBufferInspetorEscolha(int linha, GfxRect r) {
  int op = uxBufferOps[linha];
  const char *titulo = ajBufferLinhas[linha].label, *ajuda = ajBufferLinhas[linha].help;
  const float tituloVao = 10.0f, ajudaVao = 12.0f, diagramaMin = 48.0f, diagramaVao = 8.0f;
  // Reserve room for every choice before spending height on the diagram.
  float livre = r.h - nValores(op) * 36.0f - tituloVao - ajudaVao;
  TxtEstilo estiloTitulo = TXT_V2_36B, estiloAjuda = TXT_V2_24;
  float linhaTitulo = 41.0f, linhaAjuda = 30.0f;
  float textos = ajBloco(estiloTitulo, titulo, 0, 0, r.w, linhaTitulo, 0, 3) +
                 ajBloco(estiloAjuda, ajuda, 0, 0, r.w, linhaAjuda, 0, 3);
  if (livre - textos < diagramaMin + diagramaVao) {
    estiloTitulo = TXT_G26B;
    estiloAjuda = TXT_G19M;
    if (ajBufferLinhas[linha].compactHelp) ajuda = ajBufferLinhas[linha].compactHelp;
    linhaTitulo = 32.0f;
    linhaAjuda = 24.0f;
    textos = ajBloco(estiloTitulo, titulo, 0, 0, r.w, linhaTitulo, 0, 3) +
             ajBloco(estiloAjuda, ajuda, 0, 0, r.w, linhaAjuda, 0, 3);
  }
  float y = r.y, fim = r.y + r.h;
  float h = fminf(92.0f, livre - textos - diagramaVao);
  if (h >= diagramaMin) {
    int atual = uxBufferEscolhendo ? uxPendente : uxValorAtual(op);
    ajBufferDiagrama(linha, atual, (GfxRect){r.x, y, r.w, h});
    y += h + diagramaVao;
  }
  y += ajBloco(estiloTitulo, titulo, r.x, y, r.w, linhaTitulo, 1, 3) + tituloVao;
  y += ajBloco(estiloAjuda, ajuda, r.x, y, r.w, linhaAjuda, 0.8f, 3) + ajudaVao;
  if (fim - y >= 80.0f) ajBufferOpcoes((GfxRect){r.x, y, r.w, fim - y}, op);
}

static void ajBufferInspetor(GfxRect r) {
  const int linha = uxBufferLinha, op = uxBufferOps[linha];
  const float pad = 22.0f;
  float x = r.x + pad, y = r.y + pad, w = r.w - 2 * pad, fim = r.y + r.h - pad;
  if (!ehInterruptor(op)) {
    ajBufferInspetorEscolha(linha, (GfxRect){x, y, w, fim - y});
    return;
  }
  y += ajBloco(TXT_V2_36B, ajBufferLinhas[linha].label, x, y, w, 41.0f, 1, 3) + 10;
  float h = fminf((w - 14.0f) * 9.0f / 32.0f + 32.0f, fim - y - 100.0f);
  if (h >= 100.0f) {
    ajBufferComparar(op, (GfxRect){x, y, w, h});
    y += h + 16.0f;
  }
  ajBloco(TXT_V2_24, ajBufferLinhas[linha].help, x, y, w, 30.0f, 0.8f, 3);
}

static void aj2EditorBuffer(GfxRect m) {
  const float pad = 28.0f, gap = 16.0f;
  float x = m.x + pad, y = m.y + pad, w = m.w - 2 * pad;
  float h = aj2EditorBase(m) - y - 68.0f;
  int lado = !ajRetrato() || w >= 960.0f, n = 0, pos = 0;
  for (int i = 0; i < UX_BUFFER_LINHAS; i++) n += uxBufferLinhaVisivel(i);

  // Keep the footer's text ahead of the thumbnails in the frame's texture budget.
  AjDica dicas[] = {
    { "↑ ↓", "Escolher" }, { "OK", uxBufferEscolhendo ? "Confirmar" : "Selecionar" }, { "Voltar", uxBufferEscolhendo ? "Cancelar" : "Fechar" }
  };
  aj2RodapeEditor(m, m.w - 104.0f, dicas, 3);

  TxtLinha titulo = ajTxtC(TXT_V2_TIT, uxBufferTitulo(), w);
  txt_desenhar(titulo, x, y);
  y += 68.0f;
  float lh = lado ? h : fminf(n * 54.0f, h * 0.45f);
  float lw = lado ? (w - gap) * 0.57f : w;
  GfxRect lista = {x, y, lw, lh};
  GfxRect inspetor = lado ? (GfxRect){x + lw + gap, y, w - lw - gap, h}
                          : (GfxRect){x, y + lh + gap, w, h - lh - gap};
  ajNeutro(lista, 18.0f, 0.04f, 0.106f, 0.110f, 0.129f, 1);
  gfx_anel(lista, 18.0f / lista.h, 1, 1, 1, 1, 0.12f);
  ajNeutro(inspetor, 18.0f, 0.04f, 0.106f, 0.110f, 0.129f, 1);
  gfx_anel(inspetor, 18.0f / inspetor.h, 1, 1, 1, 1, 0.12f);
  for (int i = 0; i < UX_BUFFER_LINHAS; i++) {
    if (!uxBufferLinhaVisivel(i)) continue;
    int op = uxBufferOps[i], ativo = i == uxBufferLinha && !uxRodape;
    int foco = ativo && !uxBufferEscolhendo;
    float passo = lh / n;
    GfxRect row = {x + 4, y + pos * passo + 3, lw - 8, passo - 6};
    pos++;
    if (foco) ajFocoLinha(row, 12.0f, 1, 1);
    else if (ativo) gfx_anel(row, 12.0f / row.h, 1, 1, 1, 1, 0.24f);
    if (pos < n) gfx_cor((GfxRect){x + 16, y + pos * passo, lw - 32, 1}, 0, 1, 1, 1, 0.11f);

    float cy = row.y + row.h * 0.5f;
    const char *icon = ajBufferLinhas[i].icon;
    float alpha = foco ? 1 : 0.88f;
    if (op == AJ_PLAYBACK_HUD_GREEN) ajBufferControle(row.x + 16, cy, alpha);
    else ajIcone(icon, row.x + 16, cy - 14, 28, alpha);

    char valor[64];
    if (uxBufferConexao(op)) snprintf(valor, sizeof valor, "%d", uxValorAtual(op) + 1);
    else ajBufferValor(op, uxValorAtual(op), valor, sizeof valor);
    TxtLinha v = ajTxt(TXT_V2_24, valor);
    TxtLinha t = ajBufferTexto(ajBufferLinhas[i].label, row.w - v.w - 94.0f);
    txt_desenhar(t, row.x + 58, cy - t.h * 0.5f);
    txt_desenhar_alpha(v, row.x + row.w - 18 - v.w, cy - v.h * 0.5f, foco ? 1 : 0.82f);
    if (ajPontEditor && !uxBufferEscolhendo)
      ponteiro_alvo(row.x, row.y, row.w, row.h, ajPontBufferLinha, ajPontBufferAtivar, i, 0);
  }
  ajBufferInspetor(inspetor);
}
