#!/usr/bin/env python3
"""Host-side unit/source-invariant tests for USBPods S31.

Run without a board:
    python3 -m unittest discover -s user/tools/tests -p 'test_*.py'
"""

from __future__ import annotations

import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
TOOLS = ROOT / "user" / "tools"
sys.path.insert(0, str(TOOLS / "usbpods_webui"))
sys.path.insert(0, str(TOOLS / "usbpods_tui"))
sys.path.insert(0, str(TOOLS))

import usbpods_webui as webui  # noqa: E402
import usbpods_tui as tui  # noqa: E402
import tui_text  # noqa: E402


class HostToolParsingTests(unittest.TestCase):
    def test_kv_and_as_int(self) -> None:
        self.assertEqual(webui._kv("state=connected vol=127 codec=LHDC"),
                         {"state": "connected", "vol": "127", "codec": "LHDC"})
        self.assertEqual(webui._as_int("0x10", 7), 7)
        self.assertEqual(webui._as_int("42"), 42)

    def test_webui_clean_name_utf8_limit(self) -> None:
        name = "A" + "中" * 20
        cleaned = webui.App._clean_name(name)
        self.assertLessEqual(len(cleaned.encode("utf-8")), 31)
        self.assertEqual(cleaned, "A" + "中" * 10)
        self.assertEqual(webui.App._clean_name("  bad\nname\x00  "), "badname")

    def test_webui_parse_state_volume_and_slot(self) -> None:
        app = webui.App(None, demo=True)
        sent: list[str] = []
        app._send = lambda cmd: sent.append(cmd)  # type: ignore[method-assign]
        app._parse_state("state=connected slot=2 codec=LHDC volpct=73 mac=AA:BB:CC:DD:EE:FF")
        self.assertEqual(app.link_state, "connected")
        self.assertEqual(app.cur_slot, 2)
        self.assertEqual(app.codec, "LHDC")
        self.assertEqual(app.volume, 73)
        self.assertEqual(app.mac, "AA:BB:CC:DD:EE:FF")
        self.assertIn("slots", sent)
        app._parse_state("state=connected slot=1 codec=AAC vol=64")
        self.assertEqual(app.volume, 50)

    def test_webui_parse_metrics_temp_and_rate(self) -> None:
        app = webui.App(None, demo=True)
        app._maybe_apply_host_rate = lambda *args: None  # type: ignore[method-assign]
        app._parse_metrics(
            "cpu0=5 cpu1=61 temp_c=58 usb_rate=48000 usb_bits=16 usb_ch=2 "
            "codec=5 codec_rate=48000 codec_bits=16 kbps=900 ldac_mode=0 "
            "sbc_bp=0 req_rate=0 req_bits=0 rx_bytes=100 rx_pkts=2 slot_ready=3"
        )
        self.assertEqual(app.cpu1, 61)
        self.assertEqual(app.temp_c, 58)
        self.assertEqual(app.kbps, 900)
        self.assertEqual(app.slot_ready, 3)
        app._parse_metrics("temp_c=-128")
        self.assertIsNone(app.temp_c)

    def test_lhdc_feature_flag_parsing(self) -> None:
        app = webui.App(None, demo=True)
        app._send = lambda cmd: None  # type: ignore[method-assign]
        app._parse_status(
            "connected=0 handle=0x0000 slot=0 mac=-- codec=0 vol=0 volpct=0 "
            "ldac=0 ldac_mode=0 stream=0 playing=0 lhdc_avail=0")
        self.assertFalse(app.lhdc_available)
        self.assertFalse(app.snapshot()["features"]["lhdc"])
        app._parse_status("connected=0 slot=0 codec=0 volpct=0 lhdc_avail=1")
        self.assertTrue(app.lhdc_available)

        tui_app = tui.App("")
        tui_app.send = lambda cmd: None  # type: ignore[method-assign]
        tui_app._parse_status(
            "connected=0 handle=0x0000 slot=0 mac=-- codec=0 vol=0 volpct=0 "
            "stream=0 lhdc_avail=0")
        self.assertFalse(tui_app.lhdc_available)
        self.assertFalse(tui_app.codec_supported("LHDC"))

    def test_webui_slotcfg_packet_type_fields(self) -> None:
        app = webui.App(None, demo=True)
        app.selected_slot = 2
        app._parse_slotcfg(
            "2 codec_dis=0 codecs=LDAC,LHDC,SBC ldac=990 ldac_hz=96000 "
            "ldac_bits=24 ldac_pkt=3dh5 lhdc=auto lhdc_hz=96000 lhdc_bits=24 "
            "lhdc_pkt=2dh5 tx=18")
        self.assertEqual(app.slot_cfg["ldac_pkt"], "3dh5")
        self.assertEqual(app.slot_cfg["lhdc_pkt"], "2dh5")
        app._parse_slotcfg(
            "2 codec_dis=0 codecs=LHDC,SBC ldac_pkt=bad lhdc_pkt=unknown tx=auto")
        self.assertEqual(app.slot_cfg["ldac_pkt"], "auto")
        self.assertEqual(app.slot_cfg["lhdc_pkt"], "auto")
        self.assertEqual(webui.PKT_MODES, ("auto", "2dh5", "3dh5"))

    def test_webui_parse_route(self) -> None:
        app = webui.App(None, demo=True)
        app._parse_route(
            "src=sd sink=wired in_rate=96000 in_bits=24 out_rate=48000 "
            "out_bits=16 active=1 out_active=1 wired_req_rate=48000 "
            "wired_req_bits=16 bt_policy=na wired_policy=ok "
            "usb_out=0 usb_drop=0 usb_ur=0 usb_err=0")
        r = app.media["route"]
        self.assertEqual(r["src"], "sd")
        self.assertEqual(r["sink"], "wired")
        self.assertEqual(r["in_rate"], 96000)
        self.assertEqual(r["out_rate"], 48000)
        self.assertTrue(r["active"])
        self.assertEqual(r["wired_req_bits"], 16)
        self.assertEqual(r["wired_policy"], "ok")

    def test_webui_route_demo_actions(self) -> None:
        app = webui.App(None, demo=True)
        ok, _ = app._action_core({
            "action": "route_select_input", "input": "i2s",
            "rate": 96000, "bits": 24, "role": "master"})
        self.assertTrue(ok)
        r = app.media["route"]
        self.assertEqual(r["src"], "i2s")
        self.assertEqual(r["in_rate"], 96000)
        self.assertEqual(r["in_bits"], 24)
        ok, _ = app._action_core({"action": "route_select_output", "output": "wired"})
        self.assertTrue(ok)
        self.assertEqual(app.media["route"]["sink"], "wired")
        ok, _ = app._action_core({"action": "route_set_format", "rate": 48000, "bits": 16})
        self.assertTrue(ok)
        r = app.media["route"]
        self.assertEqual(r["wired_req_rate"], 48000)
        self.assertEqual(r["wired_req_bits"], 16)
        self.assertEqual(r["out_rate"], 48000)
        self.assertEqual(r["out_bits"], 16)
        self.assertEqual(r["wired_policy"], "ok")
        ok, _ = app._action_core({"action": "route_set_format", "rate": 192000, "bits": 24})
        self.assertTrue(ok)
        r = app.media["route"]
        self.assertEqual(r["wired_policy"], "reject")
        self.assertEqual(r["out_rate"], 0)
        ok, _ = app._action_core({"action": "route_set_format", "rate": "auto", "bits": "auto"})
        self.assertTrue(ok)
        r = app.media["route"]
        self.assertEqual(r["wired_req_rate"], 0)
        self.assertEqual(r["out_rate"], 96000)
        self.assertEqual(r["out_bits"], 24)

    def test_tui_helpers(self) -> None:
        self.assertEqual(tui._khz(44100), "44.1k")
        self.assertEqual(tui._khz(88200), "88.2k")
        self.assertEqual(tui._khz(0), "--")
        self.assertEqual(tui.App._truncate_utf8("中" * 20, 31), "中" * 10)
        self.assertEqual(tui_text.fmt_bytes(1024), "1K")
        self.assertEqual(tui_text.fmt_bytes(3 * 1024 * 1024), "3.0M")
        self.assertEqual(tui_text.pct(1, 4), "25%")

        app = tui.App("")
        app.send = lambda cmd: None  # type: ignore[method-assign]
        app._parse_state("state=connected slot=3 codec=SBC vol=127")
        self.assertEqual(app.cur_slot, 3)
        self.assertEqual(app.volume, 100)
        self.assertEqual(app.codec, "SBC")


class SourceInvariantTests(unittest.TestCase):
    def read(self, rel: str) -> str:
        return (ROOT / rel).read_text(encoding="utf-8")

    def read_pinout_xlsx(self) -> str:
        import zipfile
        path = ROOT / "user" / "docs" / "pinout.xlsx"
        with zipfile.ZipFile(path) as zf:
            return "\n".join(zf.read(n).decode("utf-8", "ignore") for n in zf.namelist() if n.endswith(".xml"))

    def test_hci_handle_sentinel_not_zero(self) -> None:
        src = self.read("user/src/device/bt/btstack_avdtp_source.c")
        self.assertNotIn("s_con_handle == 0U", src)
        self.assertNotIn("s_con_handle != 0U", src)
        self.assertIn("HCI_CON_HANDLE_INVALID", src)
        transport = self.read("user/src/device/bt/hci_transport_esp32_vhci_s31.c")
        self.assertNotIn("if (handle == 0U)", transport)
        self.assertIn("handle > 0x0EFFU", transport)

    def test_slot_lock_uses_safe_api(self) -> None:
        src = self.read("user/src/device/bt/a2dp_slots.c")
        self.assertNotIn("portENTER_CRITICAL_ISR(&s_slot_mux)", src)
        self.assertNotIn("portENTER_CRITICAL(&s_slot_mux)", src)
        self.assertNotIn("portEXIT_CRITICAL(&s_slot_mux)", src)
        self.assertIn("portENTER_CRITICAL_SAFE(&s_slot_mux)", src)

    def test_codec_wake_dispatch_and_implementations(self) -> None:
        dispatch = self.read("user/src/device/bt/codec/codec_wake.c")
        self.assertIn("void a2dp_slot_committed_hook(void)", dispatch)
        for codec in ("sbc", "aac", "aaceld", "lhdc"):
            self.assertIn(f"codec_{codec}_wake()", dispatch)
            self.assertIn(f"codec_{codec}_wake", self.read(
                f"user/src/device/bt/codec/codec_{codec}.c"))
        self.assertNotIn("codec_ldac_wake()", dispatch)
        slots = self.read("user/src/device/bt/a2dp_slots.c")
        self.assertNotIn("a2dp_slot_committed_hook(void) {}", slots)
        for codec in ("sbc", "aac", "aaceld"):
            src = self.read(f"user/src/device/bt/codec/codec_{codec}.c")
            self.assertIn("ulTaskNotifyTake", src)
        self.assertNotIn("ulTaskNotifyTake", self.read(
            "user/src/device/bt/codec/codec_ldac.c"))

    def test_usb_msc_composite_and_sd_raw(self) -> None:
        tusb = self.read("user/src/device/usb/tusb_config.h")
        self.assertIn("CFG_TUD_MSC                   1", tusb)
        self.assertIn("CFG_TUD_MSC_EP_BUFSIZE        61440", tusb)
        desc_h = self.read("user/src/device/usb/usb_descriptors.h")
        self.assertIn("ITF_NUM_MSC", desc_h)
        desc_c = self.read("user/src/device/usb/usb_descriptors.c")
        self.assertIn("EPNUM_MSC_OUT     0x02", desc_c)
        self.assertIn("EPNUM_MSC_IN      0x87", desc_c)
        self.assertIn("TUD_MSC_DESCRIPTOR(ITF_NUM_MSC, 6, EPNUM_MSC_OUT, EPNUM_MSC_IN, 512)", desc_c)
        self.assertIn("TUD_MSC_DESCRIPTOR(ITF_NUM_MSC, 6, EPNUM_MSC_OUT, EPNUM_MSC_IN, 64)", desc_c)
        self.assertIn("USBPods SD Card", desc_c)
        msc = self.read("user/src/device/usb/usb_msc.c")
        self.assertIn("tud_msc_read10_cb", msc)
        self.assertIn("tud_msc_write10_cb", msc)
        self.assertIn("TUD_MSC_RET_ASYNC", msc)
        self.assertIn("tud_msc_async_io_done", msc)
        self.assertIn("sd_card_read_raw", msc)
        self.assertIn("sd_card_write_raw", msc)
        # USB 回调不得在 TinyUSB 任务里阻塞拿 SD 锁；用 bounce buffer + generation 防复位竞态。
        self.assertNotIn("sd_card_lock()", msc)
        self.assertIn("s_io_buf", msc)
        self.assertIn("MALLOC_CAP_SPIRAM", msc)
        self.assertIn("s_generation", msc)
        self.assertIn("SYNCHRONIZE CACHE", msc)
        self.assertIn("MODE SENSE(10)", msc)
        app = self.read("user/main/app/app.cpp")
        self.assertIn("usb_msc_init()", app)
        self.assertIn("usb_msc_request_mount()", app)
        self.assertNotIn("sd_card_mount()", app)
        uac2 = self.read("user/src/device/usb/uac2.c")
        self.assertIn("usb_msc_notify_usb_mounted()", uac2)
        self.assertIn("usb_msc_notify_usb_umounted()", uac2)
        console = self.read("user/src/usbpods_console/console_cmd_media.c")
        self.assertIn("usb_msc_host_active()", console)
        sd = self.read("user/src/device/storage/sd_card.c")
        for token in ("sd_card_read_raw", "sd_card_write_raw", "sd_card_get_capacity",
                      "sdmmc_read_sectors", "sdmmc_write_sectors", "sd_card_lock",
                      "SDMMC_FREQ_HIGHSPEED",
                      "atomic_load_explicit(&s_mounted", "s_sector_count"):
            self.assertIn(token, sd)
        media_io = self.read("user/src/device/audio/media_io.c")
        self.assertIn("sd_card_lock()", media_io)
        readme = self.read("README.md")
        self.assertIn("USB MSC", readme)

    def test_asrc_spsc_and_memcpy_outside_mux(self) -> None:
        src = self.read("user/src/device/bt/usbpods_asrc.c")
        self.assertIn("s_ring_head", src)
        self.assertIn("s_ring_tail", src)
        self.assertIn("ASRC_RING_MASK", src)
        # ring memcpy must not sit between a s_mux enter/exit pair in push path
        push = src.split("void usbpods_asrc_push_s16", 1)[1]
        first_exit = push.find("portEXIT_CRITICAL_SAFE(&s_mux);")
        first_memcpy = push.find("memcpy")
        self.assertGreater(first_memcpy, first_exit)

    def test_pkt_pool_orphan_reclaim_and_console_mask(self) -> None:
        pool = self.read("user/src/device/bt/codec/codec_pkt_pool.c")
        self.assertIn("codec_pkt_pool_reclaim_orphan", pool)
        engine = self.read("user/src/device/bt/btstack_avdtp_source.c")
        self.assertIn("codec_pkt_pool_reclaim_orphan()", engine)
        self.assertIn("a2dp_source_console_pkt_valid", engine)
        self.assertNotIn("a2dp_source_force_2dh5", engine)
        self.assertNotIn("a2dp_source_force_3dh5", engine)

    def test_uac2_volume_and_mute(self) -> None:
        src = self.read("user/src/device/usb/uac2.c")
        hdr = self.read("user/src/device/usb/uac2.h")
        self.assertIn("-15360", src)
        self.assertIn("bool usb_audio_is_muted(void)", src)
        self.assertIn("bool usb_audio_is_muted(void)", hdr)
        self.assertIn("usb_audio_is_muted()", self.read(
            "user/src/device/bt/btstack_avdtp_source.c"))

    def test_ldac_lhdc_packet_type_selection(self) -> None:
        slots_h = self.read("user/src/service/settings/pair_slots.h")
        slots_c = self.read("user/src/service/settings/pair_slots.c")
        self.assertIn("ldac_pkt", slots_h)
        self.assertIn("lhdc_pkt", slots_h)
        self.assertIn("PAIR_PKT_2DH5", slots_h)
        self.assertIn("pair_audio_table_v4_t", slots_c)
        self.assertIn("PAIR_AUDIO_VERSION   5U", slots_c)
        engine = self.read("user/src/device/bt/btstack_avdtp_source.c")
        for token in ("active_pkt_pref", "ldac_use_2dh5_only",
                      "lhdc_use_2dh5_only", "apply_current_codec_packet_type",
                      "a2dp_source_force_packet_type"):
            self.assertIn(token, engine)
        self.assertNotIn("a2dp_source_force_lhdc_packet_type", engine)
        console = self.read("user/src/usbpods_console/console_cmd_slots.c")
        self.assertIn('"ldac_pkt "', console)
        self.assertIn('"lhdc_pkt "', console)
        html = self.read("user/tools/usbpods_webui/index.html")
        self.assertIn("ldac_pkt", html)
        self.assertIn("lhdc_pkt", html)
        self.assertIn("PKT_MODES", html)

    def test_lhdc_rollback_baseline(self) -> None:
        pump = self.read("user/src/device/bt/a2dp_pump.c")
        self.assertIn("codec_lhdc_resync_now(", pump)
        self.assertIn("LHDC_STARTUP_TRIM_MAX", pump)
        self.assertNotIn("LHDC_AUTO_FB", pump)
        self.assertIn("LDAC_PKT_QUEUE  100", self.read(
            "user/src/device/bt/codec/codec_ldac.c"))
        self.assertIn("LHDC_PKT_QUEUE  100", self.read(
            "user/src/device/bt/codec/codec_lhdc.c"))
        self.assertIn("CODEC_PKT_POOL_BYTES 91136U", self.read(
            "user/src/device/bt/codec/codec_pkt_pool.h"))
        self.assertIn("bytes(91136)", self.read(
            "user/tools/usbpods_webui/index.html"))

    def test_sd_utf8_chinese_filenames(self) -> None:
        cfg = self.read("sdkconfig.defaults.esp32s31")
        self.assertIn("CONFIG_FATFS_API_ENCODING_UTF_8=y", cfg)
        self.assertNotIn("CONFIG_FATFS_API_ENCODING_ANSI_OEM=y", cfg)
        name = "且听风吟 - 鸣潮先约电台[万声弥新].flac"
        path = "/sdcard/" + name
        app = webui.App(None, demo=True)
        app.sd["list_until"] = 1e12
        app._parse_sd_ent(f"type=F size=196631493 path={path}")
        self.assertEqual(app.sd["entries"], [{
            "type": "F", "size": 196631493, "path": path}])
        self.assertEqual(webui.App._normalize_sd_path(path), path)
        html = self.read("user/tools/usbpods_webui/index.html")
        self.assertIn("/\\.(aac|m4a|wav|flac|mp3)$/i", html)

    def test_psram_memory_placement_and_shared_codec_stack(self) -> None:
        cfg = self.read("sdkconfig.defaults.esp32s31")
        self.assertIn("CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY=y", cfg)
        self.assertNotIn("CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=8192", cfg)
        guard = self.read("cmake/verify_locked_config.cmake")
        self.assertIn('usbpods_expect(SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY "ON")', guard)
        tusb = self.read("user/src/device/usb/tusb_config.h")
        self.assertIn("#define CFG_TUSB_MEM_SECTION EXT_RAM_BSS_ATTR", tusb)
        self.assertIn('MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT', self.read(
            "user/src/device/audio/media_io.c"))
        for rel in ("user/src/device/audio/usb_wired_route.c",
                    "user/src/device/audio/i2s_input_route.c",
                    "user/src/device/bt/a2dp_slots.c",
                    "user/src/device/bt/usbpods_asrc.c"):
            self.assertIn("MALLOC_CAP_SPIRAM", self.read(rel))
        hci = self.read("user/src/device/bt/hci_transport_esp32_vhci_s31.c")
        self.assertIn("EXT_RAM_BSS_ATTR uint8_t hci_ringbuffer_storage", hci)
        self.assertIn("EXT_RAM_BSS_ATTR uint8_t hci_packet_with_pre_buffer", hci)
        # 5 个编码任务共用 16 KiB 内部栈（不迁 PSRAM）。
        wake = self.read("user/src/device/bt/codec/codec_wake.c")
        self.assertIn("CODEC_TASK_STACK_BYTES 16384U", wake)
        self.assertIn("xTaskCreateStaticPinnedToCore", wake)
        encoders = {
            "codec_sbc.c": "sbc_encoder_task",
            "codec_aac.c": "aac_encoder_task",
            "codec_aaceld.c": "aaceld_encoder_task",
            "codec_ldac.c": "ldac_encoder_task",
            "codec_lhdc.c": "lhdc_encoder_task",
        }
        for name, fn in encoders.items():
            src = self.read("user/src/device/bt/codec/" + name)
            self.assertIn("codec_task_create", src)
            self.assertIn("codec_task_delete", src)
            self.assertNotIn(f"xTaskCreatePinnedToCore({fn}", src)
        self.assertIn("xTaskCreatePinnedToCoreWithCaps", self.read(
            "user/src/device/usb/usb_msc.c"))
        app = self.read("user/main/app/app.cpp")
        self.assertIn("create_task_prefer_psram(\n      status_led_task", app)
        self.assertIn("xTaskCreatePinnedToCore(\n      settings_task", app)
        self.assertIn("xTaskCreatePinnedToCore(\n      console_task", app)

    def test_single_route_processing_gates(self) -> None:
        # 只处理用户选择的输入/输出：未选中的 UAC2 丢弃；非 BT sink 或
        # 非 USB 源未播放时蓝牙泵/编码任务停止；媒体任务优先级高于 USB。
        uac2 = self.read("user/src/device/usb/uac2.c")
        self.assertIn("audio_route_source() != AUDIO_ROUTE_SOURCE_USB", uac2)
        self.assertIn("tud_audio_clear_ep_out_ff()", uac2)
        bt = self.read("user/src/device/bt/btstack_avdtp_source.c")
        gate = bt.split("bool check_is_streaming(void)", 1)[1].split("\n}", 1)[0]
        self.assertIn("audio_route_sink() != AUDIO_ROUTE_SINK_BT", gate)
        self.assertIn("audio_route_bt_input_active()", gate)
        pump = self.read("user/src/device/bt/a2dp_pump.c")
        for token in ("s_pump_active", "if (!check_is_streaming())",
                      "audio_slot_request_flush(false)", "flush_codec_packets()"):
            self.assertIn(token, pump)
        app = self.read("user/main/app/app.cpp")
        self.assertIn('media_task, "media"', app)
        self.assertIn("kMediaTaskStackBytes / sizeof(StackType_t)),\n        nullptr, 8", app)

    def test_media_route_policy_and_m4a_sources(self) -> None:
        route = self.read("user/src/device/audio/audio_route.c")
        self.assertIn("audio_route_resolve_wired_format", route)
        self.assertIn("audio_route_bt_rate_allowed", route)
        self.assertIn("src_rate == 44100U && dst_rate == 48000U", route)
        self.assertIn("s_generation", route)
        console = self.read("user/src/usbpods_console/console_cmd_media.c")
        for token in ("route src ", "route sink ", "route fmt ", "ROUTE src=",
                      "usb_wired_route_get_stats"):
            self.assertIn(token, console)
        decoder = self.read("user/src/device/audio/media_decoder.c")
        self.assertIn("MEDIA_FMT_M4A", decoder)
        self.assertIn('strcmp(ext, "m4a")', decoder)
        self.assertIn("aac_decoder_open_raw", decoder)
        self.assertTrue((ROOT / "user/src/device/audio/media_m4a.c").exists())
        app = self.read("user/main/app/app.cpp")
        self.assertIn("MALLOC_CAP_SPIRAM", app)
        self.assertIn("xTaskCreateStaticPinnedToCore", app)
        self.assertIn("kMediaTaskStackBytes = 24576U", app)
        self.assertNotIn("49152", app)
        fdk_dec = self.read("user/components/fdk-aac/overrides/aacdecoder.cpp")
        self.assertNotIn("CWorkBufferCore1 workBufferCore1;", fdk_dec)
        self.assertIn("FDKcalloc(1, sizeof(*commonData))", fdk_dec)
        fdk_alloc = self.read("user/components/fdk-aac/overrides/genericStds.cpp")
        self.assertIn("FDK_setPsramAlloc", fdk_alloc)
        self.assertIn("MALLOC_CAP_SPIRAM", fdk_alloc)
        media_io_h = self.read("user/src/device/audio/media_io.h")
        media_io_c = self.read("user/src/device/audio/media_io.c")
        self.assertIn("MEDIA_IO_BUF_BYTES 16384U", media_io_h)
        self.assertIn("setvbuf", media_io_c)
        self.assertIn("_IOFBF", media_io_c)
        self.assertIn("media_io_open", decoder)
        self.assertIn("media_io_read", decoder)
        self.assertNotIn("drwav_init_file", decoder)
        self.assertNotIn("drflac_open_file", decoder)
        self.assertNotIn("drmp3_init_file", decoder)
        m4a = self.read("user/src/device/audio/media_m4a.c")
        self.assertIn("media_io_tell(&m->io) != (int64_t)m->cur_offset", m4a)
        html = self.read("user/tools/usbpods_webui/index.html")
        for token in ("MEDIA_COLLAPSE_KEY", "usbpods.media.collapsed.v1",
                      'data-media-collapse="codec"', 'data-media-collapse="sd"',
                      'data-media-collapse="i2s_uart"', 'data-media-collapse="wired"',
                      "route-input-fmt", "route-input-meta", "route-output-fmt",
                      "route-output-meta", 'id="codec-panels"',
                      'id="codec-panel-status"', "(aac|m4a|wav|flac|mp3)",
                      "position: sticky; top: 0;",
                      "grid-template-columns: minmax(0, 1fr) auto minmax(0, 1fr)"):
            self.assertIn(token, html)
        self.assertNotIn('data-pro-tab="codec"', html)
        self.assertNotIn('data-pro-panel="codec"', html)
        self.assertNotIn('id="bt-out-status"', html)
        self.assertNotIn('data-media-panel="uac2"', html)
        self.assertNotIn('data-media-collapse="uac2"', html)
        self.assertNotIn('id="uac2-status"', html)
        self.assertNotIn('id="uac2-format-state"', html)
        self.assertNotIn('groupHtml("设备管理"', html)
        self.assertNotIn('media-dashboard', html)
        self.assertNotIn('codec-split', html)
        self.assertIn("codec-columns", html)
        self.assertIn("codec-col", html)
        self.assertNotIn("codec-stack", html)
        self.assertIn("grid-template-columns: repeat(2, minmax(0, 1fr))", html)
        self.assertLess(html.index('data-media-panel="codec"'),
                        html.index('data-media-panel="i2s_uart"'))
        self.assertLess(html.index('data-media-panel="i2s_uart"'),
                        html.index('data-media-panel="sd"'))
        self.assertLess(html.index('data-media-panel="sd"'),
                        html.index('data-media-panel="wired"'))
        py = self.read("user/tools/usbpods_webui/usbpods_webui.py")
        for token in ("_parse_route", "route_select_input", "route_select_output",
                      "route_set_format", "route stat"):
            self.assertIn(token, py)
        # UAC2 independent host format + HS 192k support and CPU1 audio layout.
        uac2 = self.read("user/src/device/usb/uac2.c")
        self.assertIn("176400U, 192000U", uac2)
        tusb = self.read("user/src/device/usb/tusb_config.h")
        self.assertIn("CFG_TUD_AUDIO_FUNC_1_CTRL_BUF_SZ                             96", tusb)
        self.assertIn("route-host-format", html)
        self.assertIn("192k/24", html)
        self.assertIn("HOST_RATES = (44100, 48000, 88200, 96000, 176400, 192000)", py)
        app = self.read("user/main/app/app.cpp")
        self.assertIn("s_media_task_tcb, 0)", app)
        self.assertIn('i2s_input_task, "i2s_in", 8192, nullptr, 3, nullptr, 1', app)
        self.assertIn("wired_writer_task, \"media_i2s\"", self.read(
            "user/src/device/audio/media_player.c"))

    def test_pin_grouping_defaults(self) -> None:
        cfg = self.read("sdkconfig.defaults.esp32s31")
        for token in ("CONFIG_USBPODS_LED_GPIO=43",
                      "CONFIG_MEDIA_SD_CD_GPIO=1",
                      "CONFIG_MEDIA_I2S_IN_DIN_GPIO=49",
                      "CONFIG_MEDIA_I2S_IN_WS_GPIO=50",
                      "CONFIG_MEDIA_I2S_IN_BCLK_GPIO=51",
                      "CONFIG_MEDIA_I2S_IN_MCLK_GPIO=52",
                      "CONFIG_MEDIA_UART_EXT_TX_GPIO=53",
                      "CONFIG_MEDIA_UART_EXT_RX_GPIO=54",
                      "CONFIG_MEDIA_I2S_OUT_MCLK_GPIO=15",
                      "CONFIG_MEDIA_I2S_OUT_BCLK_GPIO=16",
                      "CONFIG_MEDIA_I2S_OUT_WS_GPIO=17",
                      "CONFIG_MEDIA_I2S_OUT_DOUT_GPIO=18",
                      "CONFIG_MEDIA_ENC_A_GPIO=57",
                      "CONFIG_MEDIA_ENC_B_GPIO=55",
                      "CONFIG_MEDIA_ENC_S_GPIO=56",
                      "CONFIG_MEDIA_I2C_UPIIC_SCL_GPIO=6",
                      "CONFIG_MEDIA_I2C_UPIIC_SDA_GPIO=7",
                      "CONFIG_MEDIA_I2C_RTCIIC_SCL_GPIO=48",
                      "CONFIG_MEDIA_I2C_RTCIIC_SDA_GPIO=47"):
            self.assertIn(token, cfg)
        for stale in ("CONFIG_USBPODS_LED_GPIO=19",
                      "CONFIG_MEDIA_I2S_IN_BCLK_GPIO=49",
                      "CONFIG_MEDIA_I2S_OUT_BCLK_GPIO=43",
                      "CONFIG_MEDIA_I2S_OUT_MCLK_GPIO=35",
                      "CONFIG_MEDIA_UART_EXT_TX_GPIO=52",
                      "CONFIG_MEDIA_ENC_A_GPIO=38",
                      "CONFIG_MEDIA_I2C0_SCL_GPIO", "CONFIG_MEDIA_I2C1_SCL_GPIO",
                      "CONFIG_MEDIA_I2C_LP_SCL_GPIO"):
            self.assertNotIn(stale, cfg)
        board_pins = self.read("user/src/bsp/board_pins.h")
        for token in ("WT0132S31-S1", "BOARD_I2S0_DIN_GPIO", "BOARD_I2S0_WS_GPIO",
                      "BOARD_I2S0_BCLK_GPIO", "BOARD_I2S0_MCLK_GPIO",
                      "BOARD_I2S1_MCLK_GPIO", "BOARD_I2S1_BCLK_GPIO",
                      "BOARD_I2S1_WS_GPIO", "BOARD_I2S1_DOUT_GPIO",
                      "BOARD_I2S1_DIN_GPIO      19", "BOARD_UART1_TX_GPIO",
                      "BOARD_UART1_RX_GPIO", "BOARD_SD_CD_GPIO",
                      "BOARD_ENC_A_GPIO", "BOARD_ENC_B_GPIO", "BOARD_ENC_S_GPIO",
                      "BOARD_UPIIC_SCL_GPIO", "BOARD_RTCIIC_SCL_GPIO",
                      "BOARD_WAKEPIN_GPIO       0", "BOARD_TOUCH_RST_GPIO     2",
                      "BOARD_AMOLED_EN_GPIO     3", "BOARD_LCD_TE_GPIO        4",
                      "BOARD_TOUCH_INT_GPIO     5", "BOARD_LCD_RESX_GPIO      8",
                      "BOARD_LCD_D3_GPIO        9", "BOARD_LCD_CSX_GPIO       10",
                      "BOARD_LCD_D0_GPIO        11", "BOARD_LCD_SCLK_GPIO      12",
                      "BOARD_LCD_D1_GPIO        13", "BOARD_LCD_D2_GPIO        14",
                      "BOARD_BQ_BAT_ADC_GPIO    42", "BOARD_BQ_CHG_GPIO        44",
                      "BOARD_BQ_PGD_GPIO        45",
                      "CONFIG_MEDIA_I2S_IN_DIN_GPIO 49",
                      "CONFIG_MEDIA_I2S_OUT_MCLK_GPIO 15",
                      "CONFIG_MEDIA_UART_EXT_TX_GPIO 53",
                      "CONFIG_MEDIA_ENC_A_GPIO 57"):
            self.assertIn(token, board_pins)
        # 驱动统一从 board_pins.h 取最终板引脚，不再各自维护旧开发板默认值。
        i2s_in_c = self.read("user/src/device/audio/i2s_in.c")
        i2s_out_c = self.read("user/src/device/audio/i2s_out.c")
        uart_c = self.read("user/src/device/uart/uart_ext.c")
        enc_c = self.read("user/src/device/input/rotary_encoder.c")
        sd_c = self.read("user/src/device/storage/sd_card.c")
        board_init = self.read("user/main/board/board_init.cpp")
        for src in (i2s_in_c, i2s_out_c, uart_c, enc_c, sd_c, board_init):
            self.assertIn('#include "bsp/board_pins.h"', src)
        for src, stale in ((i2s_in_c, "CONFIG_MEDIA_I2S_IN_BCLK_GPIO"),
                           (i2s_out_c, "CONFIG_MEDIA_I2S_OUT_BCLK_GPIO"),
                           (uart_c, "CONFIG_MEDIA_UART_EXT_TX_GPIO"),
                           (enc_c, "CONFIG_MEDIA_ENC_A_GPIO")):
            self.assertNotIn(stale, src)
        self.assertIn("BOARD_I2S0_MCLK_GPIO", i2s_in_c)
        self.assertIn("BOARD_SD_CD_GPIO", sd_c)
        self.assertIn("BOARD_LED_GPIO", board_init)
        html = self.read("user/tools/usbpods_webui/index.html")
        self.assertIn("DIN=GPIO49 / WS=GPIO50 / BCLK=GPIO51 / MCLK=GPIO52", html)
        self.assertIn("UART1（SH1.0-10P）· TX=GPIO53 / RX=GPIO54", html)
        self.assertIn("MCLK=GPIO15 / BCLK=GPIO16 / WS=GPIO17 / DOUT=GPIO18", html)
        self.assertIn("I2S1_DIN=GPIO19", html)
        for stale in ("BCLK=GPIO43", "Rev B", "TX=GPIO52 / RX=GPIO53"):
            self.assertNotIn(stale, html)
        pinout = self.read_pinout_xlsx()
        for token in ("方案说明", "芯片方位图", "S31_62GPIO", "模组64P",
                      "接口_SH1.0-10P", "接口_QSPI_AMOLED", "接口_电源_按键_Strap",
                      "WAKEPIN", "SD_CD", "TOUCH_RST", "AMOLED_EN", "LCD_RESX",
                      "LCD_D3", "LCD_CSX", "LCD_D0", "LCD_SCLK", "LCD_D1", "LCD_D2",
                      "I2S1_MCLK", "I2S1_DIN", "SD_D0", "UPIIC_SCL", "UPIIC_SDA",
                      "RTCIIC_SCL", "RTCIIC_SDA", "I2S0_MCLK", "UART1_RX",
                      "ENCA", "ENCB", "ENCS", "WS2812", "QMI8658A", "RDA5807",
                      "BQ24075RGTR", "FUSB", "HUSB"):
            self.assertIn(token, pinout)
        self.assertFalse((ROOT / "docs").exists())

    def test_qspi_amoled_pinout_and_schematic(self) -> None:
        pinout = self.read_pinout_xlsx()
        for token in ("WT0132S31-S1", "QSPI", "RM690B0", "ES8389", "RDA5807",
                      "QMI8658A", "BQ24075RGTR", "SH1.0-10P", "2×+5V",
                      "pin18", "pin24", "pin25/26", "WAKEPIN", "ENCA",
                      "LEDD", "WS2812", "UPIIC", "RTCIIC", "SDIO",
                      "USB1_DM", "USB1_DP", "USBDP", "USBDM",
                      "GPIO36", "GPIO37", "GPIO60", "GPIO61"):
            self.assertIn(token, pinout)
        for stale in ("MPU6050", "BTB-T", "BTB-L", "SH1.0-8P", "SH1.0-5P",
                      "三 BTB", "扩展 0x21", "BTB-B"):
            self.assertNotIn(stale, pinout)
        plan = self.read("user/docs/companion-board-plan.md")
        for token in ("WT0132S31-S1", "UPIIC", "RTCIIC", "QMI8658A", "RDA5807",
                      "ES8389", "RM690B0", "SH1.0-10P", "BQ24075RGTR",
                      "WAKEPIN", "ENCA", "WS2812", "2×+5V", "pin18",
                      "pin24", "43 已分配"):
            self.assertIn(token, plan)
        i2c_h = self.read("user/src/device/periph/i2c_buses.h")
        for token in ("media_i2c_bus_scan", "media_i2c_bus_read_reg",
                      "MEDIA_I2C_BUS_UPIIC", "MEDIA_I2C_BUS_RTCIIC",
                      "SCL=GPIO6", "SDA=GPIO7", "SCL=GPIO48", "SDA=GPIO47"):
            self.assertIn(token, i2c_h)
        for stale in ("MEDIA_I2C_BUS_TOUCH", "MEDIA_I2C_BUS_TCA",
                      "MEDIA_I2C_BUS_LP", "LP_I2C_NUM_0"):
            self.assertNotIn(stale, i2c_h)
        i2c_c = self.read("user/src/device/periph/i2c_buses.c")
        for token in ("I2C_NUM_0", "I2C_NUM_1", '"upiic"', '"rtciic"',
                      "BOARD_UPIIC_SCL_GPIO", "BOARD_RTCIIC_SCL_GPIO"):
            self.assertIn(token, i2c_c)
        for stale in ("LP_I2C_NUM_0", "MEDIA_I2C_BUS_TOUCH", "MEDIA_I2C_BUS_TCA",
                      "CONFIG_MEDIA_I2C0_SCL_GPIO"):
            self.assertNotIn(stale, i2c_c)
        console = self.read("user/src/usbpods_console/console_cmd_periph.c")
        self.assertIn("I2C_SCAN", console)
        self.assertIn("I2C_DEV", console)
        self.assertIn("i2c dev", console)
        self.assertIn("0|1|all", console)
        self.assertIn("console_cmd_periph", self.read("user/src/usbpods_console/console.c"))
        self.assertIn("BOARD_I2S1_MCLK_GPIO", self.read("user/src/device/audio/i2s_out.c"))
        # I2C 器件地址与 RM690B0 QSPI 屏幕描述集中定义在 board_devices.h。
        devices = self.read("user/src/bsp/board_devices.h")
        for token in ("BOARD_RTC_I2C_ADDR7             0x51U",
                      "BOARD_QMI8658A_SA0_LEVEL        1U",
                      "BOARD_QMI8658A_I2C_ADDR7        0x6AU",
                      "BOARD_ES8389_I2C_ADDR7          0x13U",
                      "BOARD_RDA5807M_I2C_ADDR7        0x10U",
                      "BOARD_TOUCH_I2C_ADDR7           0x2CU",
                      'BOARD_DISPLAY_CONTROLLER        "RM690B0"',
                      'BOARD_DISPLAY_BUS               "QSPI"',
                      "BOARD_DISPLAY_WIDTH             450U",
                      "BOARD_DISPLAY_HEIGHT            600U"):
            self.assertIn(token, devices)
        i2c_c = self.read("user/src/device/periph/i2c_buses.c")
        for token in ("media_i2c_known_devices", '"es8389"', '"rda5807m"',
                      '"touch"', '"rtc"', '"qmi8658a"',
                      "BOARD_ES8389_I2C_ADDR7", "BOARD_RDA5807M_I2C_ADDR7",
                      "BOARD_TOUCH_I2C_ADDR7", "BOARD_RTC_I2C_ADDR7",
                      "BOARD_QMI8658A_I2C_ADDR7"):
            self.assertIn(token, i2c_c)
        for doc in ("user/docs/companion-board-plan.md",
                    "user/docs/porting-status.md", "README.md"):
            text = self.read(doc)
            for token in ("0x51", "0x6A", "0x13", "0x10", "0x2C", "RM690B0"):
                self.assertIn(token, text)
        self.assertIn("0x13", self.read("user/docs/porting-status.md"))
        self.assertIn("RDA5807M", self.read("user/docs/porting-status.md"))
        self.assertIn("QMI8658A", self.read("user/docs/porting-status.md"))

    def test_lhdc_rollback_boundaries(self) -> None:
        cfg = self.read("sdkconfig.defaults.esp32s31")
        self.assertNotIn("CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=19456", cfg)
        # third_party must remain untouched by this scope (check rt.rs allocator)
        rt = self.read("user/third_party/lhdcv5/src/rt.rs")
        self.assertIn("malloc(layout.size())", rt)

    def test_lhdc_build_switch_and_slot_arena_budget(self) -> None:
        kconfig = self.read("main/Kconfig.projbuild")
        self.assertIn("config USBPODS_ENABLE_LHDC", kconfig)
        self.assertIn("default n", kconfig)
        lhdc_cmake = self.read("user/components/lhdc/CMakeLists.txt")
        self.assertIn("if(NOT CONFIG_USBPODS_ENABLE_LHDC)", lhdc_cmake)
        dev_cmake = self.read("user/src/device/CMakeLists.txt")
        self.assertIn("CONFIG_USBPODS_ENABLE_LHDC", dev_cmake)
        self.assertIn("codec_lhdc_stub.c", dev_cmake)
        stub = self.read("user/src/device/bt/codec/codec_lhdc_stub.c")
        self.assertIn("codec_lhdc_wake", stub)
        self.assertIn("!HAVE_LHDC", stub)
        console = self.read("user/src/usbpods_console/console_cmd_core.c")
        self.assertIn("lhdc_avail=%d", console)
        html = self.read("user/tools/usbpods_webui/index.html")
        self.assertIn("s.features.lhdc", html)
        # LDAC PCM arena must stay small enough for internal SRAM headroom.
        hdr = self.read("user/src/device/bt/btstack_avdtp_source.h")
        self.assertIn("AUDIO_SLOT_COUNT_LDAC  32", hdr)
        slots = self.read("user/src/device/bt/a2dp_slots.c")
        self.assertIn("SLOT_MAX_COUNT       48U", slots)
        self.assertIn("CONFIG_USBPODS_ENABLE_LHDC", self.read(
            "user/src/usbpods_console/CMakeLists.txt"))


if __name__ == "__main__":
    unittest.main()
