from pathlib import Path
import shutil
root=Path(__file__).resolve().parent
top=root.parent
up=top/'art-radio'/'harmony-ng-775b8b6e397ddd47f535cca97d1b6f6a2042e741'
if not (up/'build'/'compile_all.sh').is_file():
 raise SystemExit('Missing the pinned HarmonyNG source; see docs/BUILD.md.')
out=root/'source'
if not out.exists(): shutil.copytree(up,out,ignore=shutil.ignore_patterns('.git','output'))
ps=out/'payload'/'source'
dest=ps/'music'
dest.mkdir(exist_ok=True)
for d, files in [
 (root/'modules', [p.name for p in (root/'modules').glob('*.[ch]')]),
 (top/'art-radio',['cover_radio.c','cover_radio.h','cover_codec.c','cover_codec.h','cover_rf_bridge.c','cover_rf_bridge.h','cover_session.c','cover_session.h','cover_provider.c','cover_provider.h','cover_display.c','cover_display.h','cover_touch_view.c','cover_touch_view.h','stb_image.h','stb_image_write.h']),
 (top/'spotify-radio-candidate',['native_peer.c','native_peer.h']),
 (top/'recovery-staging'/'local-spotify-ui',['now_playing.c','now_playing.h'])
]:
 for f in files: shutil.copyfile(d/f,dest/f)
def update(p,*pairs):
 src=up/p; t=src.read_text()
 for a,b in pairs:
  if a not in t: raise SystemExit(f'No match {p!s} {a!r}')
  t=t.replace(a,b)
 (out/p).write_text(t)
def source(f,*pairs): update(Path('payload/source')/f,*pairs)
def remote(f,*pairs):
 source('remote/'+f,('#include ', '#include ') ,*pairs)
def insert(f,anchor,*pairs):
 remote(f,(anchor,anchor+'\n#include "music_native.h"'),*pairs)
source('rf_proto.h',('(t == RF_MSG_ACK || t == RF_MSG_PING);','(t == RF_MSG_ACK || t == RF_MSG_PING || t == 0x33);'))
source('rf_main.c',('#include "atomic_file.h"','#include "atomic_file.h"\n#include "music_native.h"'),
 ('void handle_rf_frame(const rf_frame_t *f) {','void handle_rf_frame(const rf_frame_t *f) {\n    if (music_hub_receive(f)) return;\n    if (f->msg_type == RF_MSG_BUTTON_PRESS || f->msg_type == RF_MSG_DEVICE_CMD_INDEX || f->msg_type == RF_MSG_ACTIVITY_REQUEST) music_hub_prioritize();'),
 ('    query_paired_devices();','    query_paired_devices();\n    music_hub_start();'))
remote('remote_state.h',('    VIEW_COUNT','    VIEW_SPOTIFY,\n    VIEW_HA_CONTROLS,\n    VIEW_COUNT'))
insert('remote_rf_sync.c','#include "remote_rf_sync.h"',
 ('void handle_hub_frame_remote(const rf_frame_t *f) {','void handle_hub_frame_remote(const rf_frame_t *f) {\n    if (music_remote_receive(f)) return;'),
 ('f.msg_type == RF_MSG_ACK || f.msg_type == RF_MSG_PING)', 'f.msg_type == RF_MSG_ACK || f.msg_type == RF_MSG_PING || f.msg_type == 0x33)'))
insert('remote_ui_devices.c','#include "remote_ui.h"',
 ('if (g_browse_dev < 0) return g_rf_device_count;', 'if (g_browse_dev < 0) return g_rf_device_count + music_remote_enabled() + music_ha_enabled();'),
 ('    g_browse_sel = n;\n    if (g_browse_dev < 0) {','    g_browse_sel = n;\n    if (g_browse_dev < 0 && n >= g_rf_device_count) { if (n == g_rf_device_count && music_remote_enabled()) music_remote_open(); else music_ha_open(); return; }\n    if (g_browse_dev < 0) {'),
 ('(g_browse_dev < 0) ? g_rf_devices[idx].name', '(g_browse_dev < 0) ? (idx < g_rf_device_count ? g_rf_devices[idx].name : idx == g_rf_device_count && music_remote_enabled() ? "Spotify" : "Home Assistant")'),
 ('        if (g_browse_dev < 0) {\n            if (resolve_device_icon','        if (g_browse_dev < 0 && idx < g_rf_device_count) {\n            if (resolve_device_icon'))
insert('remote_ui.c','#include "remote_ui.h"',
 ('"%H:%M"', '"%I:%M %p"'),
 ('            case VIEW_DEVICE_BROWSER: render_device_browser_view(); break;',
  '            case VIEW_DEVICE_BROWSER: render_device_browser_view(); break;\n            case VIEW_SPOTIFY: case VIEW_HA_CONTROLS: music_remote_render(); break;'))
insert('remote_input.c','#include "remote_input.h"',
 ('    if (!is_tap) return;','    if (!is_tap) return;\n    if ((g_current_view == VIEW_SPOTIFY || g_current_view == VIEW_HA_CONTROLS)) { music_remote_tap(x,y); render_screen(); return; }'))
insert('remote_nav.c','#include "remote_ui.h"',
 ('    switch (g_current_view) {','    switch (g_current_view) {\n        case VIEW_SPOTIFY: case VIEW_HA_CONTROLS: music_remote_back(); return true;'))
insert('remote_main.c','#include "remote_ui.h"',
 ('        int max_fd = -1;', '        int max_fd = -1;\n        int music_fd=music_remote_fd();\n        if(music_fd>=0 && music_fd<FD_SETSIZE){FD_SET(music_fd,&rfds);max_fd=music_fd;}'),
 ('        remote_wdt_ping();','        remote_wdt_ping();\n        music_remote_tick(now_ms);'))
remote('remote_config.c',('g_has_hub_config = (g_rf_activity_count > 0);','g_has_hub_config = (g_rf_activity_count > 0 || g_rf_device_count > 0);'))
common='payload/source/music/cover_radio.c payload/source/music/cover_rf_bridge.c payload/source/music/cover_session.c payload/source/music/now_playing.c payload/source/music/music_ha.c'
cf='-Ipayload/source/music'
update(Path('build/compile_all.sh'),
 ('$RF_SRCS payload/source/cJSON.c',f'$RF_SRCS {cf} {common} payload/source/music/cover_provider.c payload/source/music/native_peer.c payload/source/music/music_hub.c payload/source/cJSON.c'),
 ('-Ipayload/source/remote payload/source/remote/*.c',f'-Ipayload/source/remote {cf} {common} payload/source/music/cover_codec.c payload/source/music/cover_display.c payload/source/music/cover_touch_view.c payload/source/music/music_remote.c payload/source/remote/*.c'))
