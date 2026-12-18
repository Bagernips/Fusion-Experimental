# Attribution and dependencies

Fusion modifies KytyPS5 and retains upstream attribution and the GNU GPL version 2 license text. The source snapshot uses local base revision ec6c3f18460d6b101bce61b51ca04dfef22ddaba. Changes prepared on 17 December 2026 cover rendering, temporal reconstruction and interpolation, shader preparation, scheduling, memory management, diagnostics and controller launch. The original Kyty attribution is in LICENSES/Kyty-MIT.txt. The display profile retains the credit to paulohenriquesn from Frank PR #5.

See LICENSE and LICENSES for upstream and third-party terms. Components include SDL, Vulkan headers and allocator, SPIR-V Tools, FidelityFX, ImGui, FFmpeg, LibAtrac9, Tracy, winpthreads and Noto Sans. The FFmpeg recipe and source archive are referenced in LICENSES/ffmpeg/SOURCE.txt. Exact dependency pins are in dependencies.json in Fusion-005-Source.zip. Upstream project links and credits are in UPSTREAM.md.

The emulator license does not grant rights to the game or its artwork. The game, firmware, keys, shader caches and saves are excluded. This preview includes no gameplay video. FusionStageChecksum.dll exports XXH3_64bits from xxHash. See LICENSES/xxHash/LICENSE.


18 December 2026. Fusion RC 005 updates the optional presentation recorder and display flags. No capture handles or game inputs are supplied. Experimental 005 omits the optional cursors and trophy sound.
