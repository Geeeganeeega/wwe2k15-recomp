// wwe2k15 Android - renderer settings. All of them come from the WWE 2K14 port (Jarrodfeng/wwe2k14-recomp, BSD
// 3-Clause): its Android defaults (src/wwe2k14_app.h, Session 63-95) and its NATIVE renderer's list
// (src/gfx_settings.h NativeRendererFlags). They are SDK settings (Jarrod's SDK patches), not tied to WWE 2K14's code.
//
//   --wwe2k15_renderer=1   NATIVE (default): Jarrod's native renderer - truth frames without EDRAM, the host render-target
//                          path (Adreno has no fragment shader interlock), lean draws, direct resolves / texture loads.
//   --wwe2k15_renderer=0   STANDARD: the SDK's Xenos emulation with only the phone basics (the safe fallback).
//
// Left out of the NATIVE list (WWE 2K14 content or its TRUE NATIVE renderer, which hooks 2K14's own D3D functions):
//   gpu_native_shader_swap: 2K14 post-effect shader copies (2K14 shader hashes)
//   gpu_native_owned_frame: needs TRUE NATIVE (2K14 d3d_owned, game-specific)
//   gpu_scene_crowd_cull: 2K14 crowd scene data
//   gpu_scene_crowd_thin: 2K14 crowd scene data
// WWE 2K15's own settings (the PC port's wwe2k15.toml; a config file beside the exe is not read on Android) are set
// for both. A setting given on the command line (the launcher's extra arguments) always wins.
#pragma once

#include <rex/cvar.h>
#include <rex/logging.h>

#include <string>
#include <utility>
#include <vector>

REXCVAR_DEFINE_INT32(wwe2k15_renderer, 1, "wwe2k15", "Android renderer: 1 NATIVE (WWE 2K14 port's), 0 STANDARD").range(0, 1);

REXCVAR_DEFINE_BOOL(wwe2k15_more_2k14_fixes, false, "wwe2k15",
                    "Android: the WWE 2K14 port's remaining command-processor / upload / pacing settings (its Session 6, 7 and "
                    "95 sets, each shadow-compared there), for both renderers (launcher switch)");

REXCVAR_DEFINE_BOOL(wwe2k15_native_2k16, false, "wwe2k15",
                    "Android NATIVE: the WWE 2K16 port's newer truth-frame settings (launcher switch, off by default)");

namespace wwe2k15::gpu_profile {

using KV = std::pair<const char*, const char*>;

// The WWE 2K14 port's NATIVE renderer list (gfx_settings.h NativeRendererFlags), minus the items above.
inline const std::vector<KV>& NativeFlags() {
  static const std::vector<KV> f = {
      KV{"gpu_native", "2"}, KV{"gpu_fast_clear", "true"},
      KV{"gpu_native_truth", "true"}, KV{"gpu_native_half2_skip_gpr_draws", "true"},
      KV{"gpu_native_half2", "2"}, KV{"gpu_native_lean_draws", "true"},
      // (not gpu_native_trust_geometry_pages: it keeps vertex pages valid without checking them, and WWE 2K15 rewrites
      // some geometry from the CPU every frame - ring ropes and more - which then drew stale, stretched across the screen)
      KV{"gpu_native_truth_skip_writeback", "true"},
      KV{"vulkan_merge_adjacent_barriers", "true"}, KV{"gpu_native_gpu_timers", "false"},
      KV{"gpu_native_truth_direct_resolve_scaled", "true"}, KV{"gpu_native_truth_fill_direct", "true"},
      KV{"vulkan_texture_load_direct_unscaled", "true"}, KV{"vulkan_texture_load_direct_unscaled_any_page", "true"},
      KV{"gpu_native_truth_direct_resolve_scaled_full", "true"}, KV{"gpu_native_truth_direct_resolve_scaled_texture", "true"},
      KV{"gpu_native_truth_defer_dest_use", "true"}, KV{"gpu_native_truth_texture_fill_scaled", "true"},
      KV{"gpu_native_truth_texture_fill_scaled_kinds", "32"}, KV{"gpu_native_truth_batch_resolves", "true"},
      KV{"gpu_native_truth_batch_rename", "true"}, KV{"gpu_native_truth_lazy_pass_deps", "true"},
      KV{"gpu_native_truth_lazy_pass_style", "1"}, KV{"gpu_native_truth_rename_depth", "true"},
      KV{"vulkan_texture_sample_written_early", "true"}, KV{"gpu_native_lean_benign_writes", "true"},
      KV{"gpu_native_truth_skip_writeback_scaled", "true"}, KV{"gpu_native_truth_defer_dest_use_scaled", "true"},
      KV{"gpu_native_truth_batch_fills", "true"}, KV{"gpu_native_truth_direct_resolve_scaled_full_texture", "true"},
      KV{"gpu_native_truth_direct_resolve_full_1x", "true"}, KV{"vulkan_texture_native_storage_small", "true"},
      KV{"gpu_native_truth_fill_direct_small", "true"}, KV{"gpu_native_truth_fill_direct_depth", "true"},
      KV{"gpu_native_truth_direct_resolve_depth", "true"}, KV{"gpu_native_truth_direct_resolve_scaled_small", "true"},
      KV{"vulkan_uniform_pool_device_local", "true"}, KV{"vulkan_device_local_upload_min_heap_mb", "128"},
      KV{"gpu_native_truth_host_rt", "true"}, KV{"gpu_native_truth_pass_dont_care", "true"},
      KV{"gpu_native_truth_color_none", "true"},
      // (not gpu_native_vertex_endian_spec: on the WWE 2K16 Android port it caused stretched spikes near the camera, as
      // gpu_native_trust_geometry_pages did)
      KV{"gpu_native_ps_texture_spec", "true"}, KV{"gpu_native_ps_mul_mode", "2"},
      KV{"gpu_native_ps_implicit_lod", "true"}, KV{"gpu_native_fma", "3"},
      KV{"gpu_native_truth_drop_dead_resolves", "1"}, KV{"gpu_native_vs_mul_mode", "1"},
      KV{"gpu_native_vs_mul_fetch_finite", "true"}, KV{"gpu_native_ps_epilogue_spec", "true"},
      KV{"gpu_native_truth_skip_restores", "true"}, KV{"gpu_native_truth_skip_repeat_resolves", "true"},
      KV{"gpu_native_truth_fill_rename_check", "true"},
      // From the WWE 2K16 recomp's NATIVE list (src/native_renderer.cpp): submission and waiting settings of the SDK.
      KV{"vulkan_async_submit", "true"}, KV{"vulkan_submit_on_wait", "true"},
      KV{"gpu_type0_bulk_writes", "true"},  // (WWE '13 Android: register ranges in one copy, same results)
      // Crowd batching (crowd_batch.cpp) needs the repeat-draw merge: the crowd member shaders read their constants per
      // instance, so a group's members become instances of one host draw (as the WWE '13 Android port sets them).
      KV{"vulkan_constants_dynamic_offsets", "true"}, KV{"vulkan_repeat_draw_fast", "true"},
      KV{"vulkan_repeat_draw_merge", "true"},
      KV{"vulkan_repeat_draw_merge_shaders", "183CC64A4C4E96AC,5344BF064B17B7C2,D5E2FCC9F76BC40C,C1028A64EFCF8229"},
      // From the WWE 2K16 Android port (NATIVE / NATIVE+ lists; its 1.2.3 had the same pattern as our match logs: ~600
      // uploads a frame made mid-frame, each one ending a render pass, threads at 40-50 %, resolution changing nothing).
      // vulkan_upload_hoist 2 copies those uploads in a stream at the start of the submission instead (1.2.4: back to
      // 45-60 FPS on an Adreno 810, 30-50 passes a frame instead of ~245).
      KV{"vulkan_upload_hoist", "2"}, KV{"gpu_skip_noop_draws", "true"},
      // (not present_guest_frames_once: on this app the UI thread then repaints ~165,000 times a second, one big core at 99 %)
      KV{"vulkan_texture_load_eager", "true"}, KV{"vulkan_texture_load_direct_depth", "true"},
      // (gpu_native_frame: launcher switch, off by default - on the Poco F5 every Turnip run and one Qualcomm run ended in
      // "device lost" within a minute after it came in, and it gave no FPS there)
      // The 2K16 port's "CPU fast path, safe part" and its GPU-wait sleep (cooler than spinning)
      // Smoothness, the WWE 2K14 Android port's phone defaults (android_pace.h, Session 95):
      // - present_keep_paint_pipeline: the SDK's final paint rebuilt its pipeline every frame and waited on the CPU for
      //   the paint before it, so frames bunched (34-40 ms gaps followed by 2 ms ones). Kept now.
      // - present_display_timing: presents paced to the display's refresh (VK_GOOGLE_display_timing; 60 FPS on a 120 Hz
      //   screen = every 2nd refresh, evenly). framerate_hook.cpp feeds present_target_fps the game's 60 / 30.
      // - gpu_scene_crowd_density_track: below 100 % crowd the same fans stay from frame to frame (no flicker).
      KV{"audio_maxqframes", "12"},  // the SDK audio queue holds 64 ms of the game's mix instead of 43 ms: fewer clicks on busy phones (2K14 port)
      KV{"timer_queue_sleep", "true"},  // SDK patch 122 (from the 2K14 port): the kernel timer thread sleeps until its next timer is due instead of spinning (heat)
      KV{"present_keep_paint_pipeline", "true"}, KV{"present_display_timing", "true"},
      KV{"gpu_scene_crowd_density_track", "true"},
      KV{"vulkan_async_skip_incomplete_frames_max", "8"},  // SDK patch 216 (2K16): held frames stop turning fades black
      KV{"gpu_type0_block_split", "true"}, KV{"vulkan_reuse_texture_bindings", "true"},
      KV{"vulkan_sampler_param_cache", "true"}, KV{"vulkan_viewport_info_cache", "true"},
      KV{"gpu_request_textures_skip_unchanged", "true"}, KV{"gpu_wait_reg_mem_sleep_us", "50"},
      KV{"vulkan_deferred_descriptor_writes", "true"},  // (not its gpu_wait_reg_mem_spin: busy-waiting heats the phone)
      KV{"vulkan_disk_pipeline_cache", "true"}, KV{"vulkan_vertex_residency_cache_off", "true"},
  };
  return f;
}

REXCVAR_DEFINE_BOOL(wwe2k15_lean_profile, false, "wwe2k15",
                    "Apply only the lean GPU settings (the set the WWE 2K17 port runs at 60 FPS on Mali phones) and skip the rest of the list");

// The settings kept in the lean profile: the names the 2K17 port sets, plus the ones this game needs (stale-texture guard,
// shader compile, DXT1->ASTC on GPUs without BC, created attires).
inline bool InLeanProfile(const std::string& name) {
  static const char* const kLean[] = {
      "async_shader_compilation",
      "gpu_allow_invalid_fetch_constants",
      "gpu_fast_clear",
      "gpu_native",
      "gpu_native_gpu_timers",
      "gpu_native_report_frames",
      "gpu_native_truth",
      "gpu_native_truth_batch_fills",
      "gpu_native_truth_batch_rename",
      "gpu_native_truth_batch_resolves",
      "gpu_native_truth_color_none",
      "gpu_native_truth_defer_dest_use",
      "gpu_native_truth_direct_resolve_full_1x",
      "gpu_native_truth_fill_direct",
      "gpu_native_truth_fill_rename_check",
      "gpu_native_truth_host_rt",
      "gpu_native_truth_lazy_pass_deps",
      "gpu_native_truth_lazy_pass_style",
      "gpu_native_truth_pass_dont_care",
      "gpu_native_truth_rename_depth",
      "gpu_native_truth_skip_repeat_resolves",
      "gpu_native_truth_skip_restores",
      "gpu_native_truth_skip_writeback",
      "gpu_request_ranges_fast",
      "gpu_request_textures_skip_unchanged",
      "gpu_type0_block_split",
      "gpu_type0_bulk_writes",
      "gpu_upload_skip_unchanged",
      "gpu_vblank_precise_timer",
      "readback_resolve_attire_latch",
      "resolution_scale",
      "vulkan_async_submit",
      "vulkan_async_swap",
      "vulkan_constants_dynamic_offsets",
      "vulkan_deferred_descriptor_writes",
      "vulkan_merge_adjacent_barriers",
      "vulkan_require_fill_mode_non_solid",
      "vulkan_require_vertex_pipeline_stores_and_atomics",
      "vulkan_reuse_texture_bindings",
      "vulkan_sampler_param_cache",
      "vulkan_submit_on_wait",
      "vulkan_system_constants_skip",
      "vulkan_texture_load_direct_unscaled",
      "vulkan_texture_load_direct_unscaled_any_page",
      "vulkan_texture_sample_written_early",
      "vulkan_texture_transcode",
      "vulkan_vertex_residency_cache_off",
      "vulkan_viewport_info_cache"};
  for (const char* n : kLean)
    if (name == n) return true;
  return false;
}

inline void Apply() {
  const int renderer = REXCVAR_GET(wwe2k15_renderer);
  std::vector<KV> set = {
      // WWE 2K15 (PC port): must stay false (true showed stale textures); shaders compiled in the background; the
      // alpha test's tolerance.
      KV{"gpu_allow_invalid_fetch_constants", "false"}, KV{"async_shader_compilation", "true"},
      KV{"use_fuzzy_alpha_epsilon", "true"},
      // WWE 2K14 Android (wwe2k14_app.h): 720p unless the launcher picks more; Mali drivers have no vertex shader stores,
      // no line / point fill and (some) no geometry shader, none needed by the game.
      KV{"resolution_scale", "1"},
      KV{"vulkan_require_vertex_pipeline_stores_and_atomics", "false"}, KV{"vulkan_require_fill_mode_non_solid", "false"},
      KV{"vulkan_require_geometry_shader", "false"},
      // WWE 2K14 Session 74: resolves read back in one batch, small one-off copies (16 KB cube faces) on their own.
      KV{"readback_resolve_batch", "true"}, KV{"readback_resolve_batch_min_bytes", "16385"},
      // Less log writing: the native renderer reports every 60 frames otherwise.
      KV{"gpu_native_report_frames", "1800"},
      // Smoothness settings for BOTH renderers (were NATIVE only): the player found STANDARD smooth with exactly these on
      // the command line (2026-11-30). Uploads at the start of the submission, textures loaded at once (depth directly), a
      // final paint that keeps its pipeline, the GPU-wait sleeping 50 us instead of spinning (heat), steady crowd members.
      KV{"gpu_wait_reg_mem_spin", "false"}, KV{"gpu_wait_reg_mem_sleep_us", "50"},
      KV{"vulkan_upload_hoist", "2"},
      KV{"vulkan_texture_load_eager", "true"}, KV{"vulkan_texture_load_direct_depth", "true"},
      KV{"present_keep_paint_pipeline", "true"},
      KV{"gpu_scene_crowd_density_track", "true"},
      // More of the NATIVE list that is not about the native renderer itself, for STANDARD too (2026-11-30, smoother and
      // cooler): the timer thread sleeps (SDK 217, heat); presents paced to the display (even frames on 120 Hz screens;
      // framerate_hook.cpp feeds present_target_fps for both renderers); held frames limited (SDK 216, no black fades);
      // pipelines kept on disk (a scene hitches once, not every run); the CPU fast path's safe part (command packets in
      // bulk, unchanged textures / samplers / viewports / bindings not redone, empty draws skipped, descriptor writes
      // batched); submissions on their own thread.
      KV{"timer_queue_sleep", "true"}, KV{"present_display_timing", "true"},
      KV{"vulkan_async_skip_incomplete_frames_max", "8"}, KV{"vulkan_disk_pipeline_cache", "true"},
      KV{"gpu_type0_bulk_writes", "true"}, KV{"gpu_type0_block_split", "true"}, KV{"gpu_skip_noop_draws", "true"},
      KV{"gpu_request_textures_skip_unchanged", "true"}, KV{"vulkan_reuse_texture_bindings", "true"},
      KV{"vulkan_sampler_param_cache", "true"}, KV{"vulkan_viewport_info_cache", "true"},
      KV{"vulkan_deferred_descriptor_writes", "true"},
      KV{"vulkan_async_submit", "true"}, KV{"vulkan_submit_on_wait", "true"},
      // Mali / Xclipse (GPUs without BC textures): DXT1 loads as ASTC 4x4 (the phone's own compressed format) instead of
      // being decompressed to RGBA8 (8x the memory and bandwidth). Does nothing on a GPU with BC (Adreno). The WWE 2K14
      // Android port's phone default (mobile_settings.h, Session 93: Jarrod saw performance increases on his phone).
      // EAC for DXN / DXT5A stays off there too (lossy: normal maps can show it).
      KV{"vulkan_texture_transcode", "true"},
      // Created attires / Superstar Threads: the game builds an attire on the GPU (a 2048-wide copy, then 1024-wide ones)
      // and finishes it on the CPU; not read back, the body is black (the WWE 2K14 port's "purple Savage", its Session 95).
      // resolve_coherency.cpp opens an exact read-back while the game untiles; this latch also reads back a 2048-wide
      // one-off copy at once and the 1024-wide ones for 60 frames after it, for a build the untile hook would miss.
      KV{"readback_resolve_attire_latch", "60"},
  };
  if (REXCVAR_GET(wwe2k15_more_2k14_fixes)) {
    // From the WWE 2K14 port (src/wwe2k14_app.h): Session 6 (CP2 request ranges without allocation, CP9 system constants
    // skipped when unchanged, DRAIN: no drain at swap, H1: no command-processor wait on background pipeline compiles
    // - a draw whose pipeline is not ready holds its frame, so first-time shader hitches get shorter, precise guest
    // vblanks), Session 7 (UPSKIP: re-uploads of unchanged shared-memory pages skipped) and Session 95's lean set (merged
    // upload hoists, tight hoist barrier, UI idle wait). Left out: gpu_rt_cache_skip_unchanged (FSI render targets only),
    // kernel_* timing and wwe2k14_* settings.
    const std::vector<KV> more = {
        KV{"gpu_request_ranges_fast", "true"}, KV{"vulkan_system_constants_skip", "true"},
        KV{"vulkan_async_swap", "true"}, KV{"vulkan_pipeline_no_submit_wait", "true"},
        KV{"gpu_vblank_precise_timer", "true"}, KV{"gpu_upload_skip_unchanged", "true"},
        KV{"vulkan_upload_hoist_merge", "true"}, KV{"vulkan_hoist_tight_barrier", "true"},
        KV{"present_ui_idle_wait_ms", "8"},
    };
    set.insert(set.end(), more.begin(), more.end());
  }
  if (renderer == 1) {
    const auto& n = NativeFlags();
    set.insert(set.end(), n.begin(), n.end());
    if (REXCVAR_GET(wwe2k15_native_2k16)) {
      // The WWE 2K16 Android port's NATIVE list (r21-full) minus what we already set: copies served ahead of use, dead
      // copies / passes / resolves dropped, deferred resolves, direct aliasing of resolved targets, exact rows, cube-face
      // fills, clears as attachment clears. All are SDK settings (they exist in this SDK); their result on WWE 2K15 is
      // untested, so a launcher switch (off by default). Left out: gpu_native_trust_geometry_pages and
      // gpu_native_vertex_endian_spec (stretched geometry on 2K15 / 2K16), gpu_native_frame_answers_lean (needs the
      // Native frame switch) and gpu_scene_crowd_cull (2K14 crowd data).
      const std::vector<KV> k16 = {
          KV{"gpu_native_truth_alias_direct", "true"}, KV{"gpu_native_truth_alias_direct_lazy_flush", "true"},
          KV{"gpu_native_truth_alias_direct_rgba16", "true"}, KV{"gpu_native_truth_carry_copies", "true"},
          KV{"gpu_native_truth_clear_attachments", "true"}, KV{"gpu_native_truth_cover_outdated", "true"},
          KV{"gpu_native_truth_dedupe_state", "true"}, KV{"gpu_native_truth_defer_depth_resolves", "true"},
          KV{"gpu_native_truth_defer_full_resolves", "true"}, KV{"gpu_native_truth_defer_memory_resolves", "true"},
          KV{"gpu_native_truth_drop_dead_copies", "true"}, KV{"gpu_native_truth_drop_dead_passes", "true"},
          KV{"gpu_native_truth_exact_rows", "true"}, KV{"gpu_native_truth_fill_cube_faces", "true"},
          KV{"gpu_native_truth_serve_ahead", "true"}, KV{"gpu_native_truth_serve_copies", "true"},
          KV{"gpu_native_truth_skip_writeback_depth", "true"}, KV{"gpu_native_truth_texture_only_cube_faces", "true"},
      };
      set.insert(set.end(), k16.begin(), k16.end());
    }
  }
  if (REXCVAR_GET(wwe2k15_lean_profile)) {
    std::vector<KV> lean;
    for (const auto& kv : set)
      if (InLeanProfile(kv.first)) lean.push_back(kv);
    REXLOG_INFO("[wwe2k15][gpu] lean profile: {} of {} settings kept", lean.size(), set.size());
    set = lean;
  }
  int applied = 0;
  std::string failed, kept;
  for (const auto& [name, value] : set) {
    if (rex::cvar::GetFlagSource(name) != rex::cvar::Source::kDefault) {
      kept += std::string(" ") + name;  // set on the command line: left alone
    } else if (rex::cvar::SetFlagByName(name, value)) {
      ++applied;
    } else {
      failed += std::string(" ") + name;  // not a setting of this SDK build
    }
  }
  if (!failed.empty()) REXLOG_WARN("[wwe2k15][gpu] not applied (unknown or rejected):{}", failed);
  if (!kept.empty()) REXLOG_INFO("[wwe2k15][gpu] left as set on the command line:{}", kept);
  REXLOG_INFO("[wwe2k15][gpu] renderer {}: {} settings applied; gpu_native={} truth={} host_rt={}",
              renderer == 1 ? "NATIVE (WWE 2K14 port)" : "STANDARD", applied, rex::cvar::GetFlagByName("gpu_native"),
              rex::cvar::GetFlagByName("gpu_native_truth"), rex::cvar::GetFlagByName("gpu_native_truth_host_rt"));
}

}  // namespace wwe2k15::gpu_profile
