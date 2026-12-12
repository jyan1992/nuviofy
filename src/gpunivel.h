// GPU LEVEL of the Samsung .tpk: what the TV's GPU can handle drawing.
//
// WHY IT EXISTS (Samsung log D1 8825, Tizen 5.0 from 2019, 1108 MB, "Mali-TDVX |
// OpenGL ES 3.2 r11p0", 1920x1080): empty screen at 60 fps; with the home full,
// 22-29 fps and ~45 stutters per window. The worst frame breaks down like this:
//   [quadro] pior=68ms | ev=0 bomb=0 upd=0.2 clr=62.0 des=5.1 swap=0.8
// The CPU submits the frame in 2-5 ms and the time all goes to glClear: it is the
// first GL touch on the next buffer, where the driver waits for the GPU to free a
// buffer of the window. HYPOTHESIS, NOT PROOF: the GPU does not finish the previous
// frame in time (per-pixel fill/ALU). The same app on Tizen 6 runs at 60 fps.
//
// THREE EFFECT LEVELS, independent of the interface resolution:
//   0 = as always (native 1080p, full effects).
//   1 = LIGHT EFFECTS (gfx_definir_efeitos_leves): cheap Bayer dither in place of the
//       highp of the gradients, and without the decorative highlights (shine at the
//       top of the card, corner light, the floor light of the profile choice). One
//       Kawase blur pass instead of two, keeping the frosted glass. Native resolution.
//   2 = MINIMUM EFFECTS (gfx_definir_efeitos_minimos): level 1 plus no full-screen
//       light from the immersive theme and no shadow/halo. The existing flat-glass
//       rule remains. Tried if level 1 is still GPU-bound below 45 fps.
//   720p is selected separately: any effects level, never automatic.
//   App upscaling uses SGSR 1 or sharp bilinear; weak GPUs use linear.
//
// Automatic policy: see the ladder contract beside gpun_degrau below.
// Manual effect levels and resolution remain independent.

// GLES3 / EXTENSIONS: the host creates a GLES 2.0 context (Program.cs Version20,
// Program40.cs TVGLApplication), but the driver may hand back a larger context
// (the Mali of the 8825 answers "OpenGL ES 3.2"). glInvalidateFramebuffer is used
// only if GL_VERSION says "OpenGL ES 3" AND eglGetProcAddress returns the function;
// otherwise glDiscardFramebufferEXT if GL_EXT_discard_framebuffer is in the
// list; otherwise nothing (the usual GLES2 path). Where: before overwriting a
// whole target (the level 2 upscaling, the blur passes) and, at the end of the
// frame, the depth/stencil of the window when it has them.
#ifndef NV_GPUNIVEL_H
#define NV_GPUNIVEL_H

// After the GL context, BEFORE gfx_iniciar and tex_iniciar: reads GL_*, decides the
// initial level and marks the weak GPU in the profile (perfiltv.h).
// `w`,`h` = the window drawable.
void gpun_iniciar(int w, int h);
// Query with the current GL context; Mali-4xx/no fragment highp use bilinear.
int gpun_upscale_suportado(void);
// Output choice, independent of drawable size and internal resolution/effects.
// Pass panel eligibility + opt-in from ajustes_ampliar_app(); this gate rejects
// unsupported GPUs (Mali-4xx/no-highp), even on an eligible 4K panel.
void gpun_ampliar_app(int app);
// Settings > This TV: upscaling algorithm (0 = automatic) and RCAS sharpness
// 0..4. Read every frame; only used while gpun_ampliar_app upscales.
void gpun_ampliacao(int algo, int nitidez);
// Actual session state, including drawable limits and internal-target failure.
int gpun_ampliacao_ativa(void);
// Preview resize: keep the selected GPU level and rebuild its internal target.
// Called on the drawing thread before beginning the next frame; other builds ignore it.
void gpun_redimensionar(int w, int h);

// One line in the log: [perfil] tpk mem=... gpu=... -> tex=... (only in the .tpk).
void gpun_log_perfil(long memMB, int texMb, int fios, int heroi);

// Automatic ladder (only raw Automatic settings participate; forced values skip):
// 0 full glass, frost on, full animations; 1 glass Performance; 2 frost off;
// 3 reduced animations; 4 glass off. Each trial needs >=10% AND >=3 FPS gain
// for three clean report windows, otherwise revert and skip it this boot. Only
// accepted effects remain active. Step 2 persists foscoVetado in gpu-nivel.txt
// under the existing GPU/driver/firmware/surface key after proven gain.
// Explicit Frost Automatic resets the mark; recovery never clears it.
// Existing ~3-second reports only: 3 consecutive FPS < min(refresh,60)-5
// advance one rung (~9s), even when its effect is forced; never jump rungs.
// 10 FPS >= min(refresh,60)-2 recover one
// (~30s). Neutral/invalid/mixed/stall >1s reports break streaks. Only full
// Home/browse frames without video qualify. Scene changes discard a window;
// player/screen changes and texture work require 3 seconds to settle. Any
// ineligible frame invalidates its report and cancels a pending trial.
// Failed recovery delays retries for 100 eligible reports (~5min); no permanent
// floor. Startup restores full recoverable quality; persisted frost stays off.
// The gfx light budget engages only at step 3 with Automatic animations.
// Global minimal is manual-only: its flat-glass/outline shortcuts override
// forced frost/outline settings, so Automatic never enables it.
int  gpun_degrau(void);
int  gpun_efeito_ativo(int passo);
void gpun_fosco_reiniciar(void);
int  gpun_fosco_vetado(void);
int  gpun_nivel(void);
// Effects reduced by the automatic policy, for the Settings help.
int  gpun_efeitos_automaticos(void);
// Switches the level right away, without measuring or saving (test capture).
void gpun_definir_nivel(int n);
// Effects preference, all platforms: 0 automatic, 1 full, 2 light, 3 minimal.
// Stored preference values are positional; new values must be appended.
void gpun_preferencia(int p);

// Explicit 720p resolution: internal 1280x720 target, independent of effects.
// Does not disable adaptation or override a manual effects preference.
void gpun_forcar_720(void);

// 4K that did not hold (resolucao.h): from the next frame on, the interface is
// drawn into an internal 1920x1080 target and scaled to the 4K surface in one
// pass; the adaptive level measures again at 1080p. No-op without a surface
// above 1080p or with 720p forced. Session-only; main.c remembers it on disk.
void gpun_alvo_1080(void);
int  gpun_alvo_1080_ativo(void);

// Frame loop: _inicio BEFORE the screen glClear (binds the internal target; the
// explicit 720p or 4K fallback), _fim after drawing and before swap.
void gpun_quadro_inicio(void);
void gpun_quadro_fim(void);

// Accumulate clean frame timing; any ineligible frame invalidates the report.
void gpun_medir(double dtms, double espera, double cpu, int cena, int cheia);
// Live FPS/[gpu-modos] report (~3 seconds), same scene/artwork eligibility.
// Three reports below refresh minus 5 FPS shed one effects tier; ten above
// refresh minus 2 FPS restore one. Reports with >1-second stalls are ignored.
// Failed recovery uses a bounded cooldown; see gpun_degrau above.
void gpun_relatar(double fps, double pior, double periodo, int cena, int cheia);

// Discards the COLOR of the target bound now, which is about to be overwritten
// entirely. `padrao` = 1 if the bound one is the window (FBO 0). No-op without ES3/extension.
void gpun_descartar_cor(int padrao);
#endif
