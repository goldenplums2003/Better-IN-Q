#!/bin/sh
# 用 w64devkit (MinGW-w64) 构建。  sh build.sh [dll|test|all|testdll|audiotest]   默认 all
#   testdll：测试版 DLL（版本号带「测试版」），出在 out/test/BetterINQ.dll，不碰正式版的 out/BetterINQ.dll
#   audiotest：音效诊断测试版（诊断一直开着，不用改配置），出在 out/audiotest/BetterINQ.dll
set -e
export PATH="/d/w64devkit/bin:$PATH"
cd "$(dirname "$0")"
mkdir -p out/obj
WHAT="${1:-all}"
# IMCFG：ImGui 的编译配置（断言不 abort，见 src/imgui_user.h），ImGui 本体和我们的代码都要带
IMCFG="-Isrc -DIMGUI_USER_CONFIG=\"imgui_user.h\""
COMMON="-O2 -std=c++17 -static -static-libgcc -static-libstdc++ -Wall -Wno-unused-function $IMCFG"
IM=third_party/imgui

# ImGui 本体和两个后端只在源码变了时重编
imgui_objs() {
    for f in imgui imgui_draw imgui_tables imgui_widgets; do
        [ out/obj/$f.o -nt $IM/$f.cpp ] && [ out/obj/$f.o -nt src/imgui_user.h ] || g++ -c -O2 -std=c++17 $IMCFG -I$IM -o out/obj/$f.o $IM/$f.cpp
    done
    for f in imgui_impl_dx11 imgui_impl_dx12 imgui_impl_win32; do
        # WIDL_EXPLICIT_AGGREGATE_RETURNS：让 MinGW 的 d3d12.h 按 COM 的规矩返回结构体（见 src/overlay.cpp 开头）
        [ out/obj/$f.o -nt $IM/backends/$f.cpp ] && [ out/obj/$f.o -nt src/imgui_user.h ] ||
            g++ -c -O2 -std=c++17 $IMCFG -DWIDL_EXPLICIT_AGGREGATE_RETURNS -I$IM             -o out/obj/$f.o $IM/backends/$f.cpp
    done
}

if [ "$WHAT" = "dll" ] || [ "$WHAT" = "all" ]; then
    echo "==> BetterINQ.dll"
    imgui_objs
    g++ -shared $COMMON -s -I$IM -o out/BetterINQ.dll \
        src/main.cpp src/inq.cpp src/hook.cpp src/config.cpp src/input.cpp src/log.cpp \
        src/ui.cpp src/gamedata.cpp src/overlay.cpp src/padfilter.cpp src/cursorfilter.cpp src/kbmfilter.cpp src/filelog.cpp src/audiodiag.cpp src/akmeter.cpp src/envinfo.cpp src/updater.cpp \
        out/obj/imgui.o out/obj/imgui_draw.o out/obj/imgui_tables.o out/obj/imgui_widgets.o \
        out/obj/imgui_impl_dx11.o out/obj/imgui_impl_dx12.o out/obj/imgui_impl_win32.o \
        -ld3d11 -ld3dcompiler -ldxgi -ldwmapi -limm32 -lgdi32 -lole32 -luuid -ldxguid -lwinhttp -lbcrypt
    ls -l out/BetterINQ.dll
fi

if [ "$WHAT" = "testdll" ] || [ "$WHAT" = "audiotest" ]; then
    TDIR=out/test; TDEF=-DBINQ_TEST
    [ "$WHAT" = "audiotest" ] && { TDIR=out/audiotest; TDEF="-DBINQ_TEST -DBINQ_AUDIOTEST"; }
    echo "==> 测试版 $TDIR/BetterINQ.dll"
    imgui_objs
    mkdir -p $TDIR
    g++ -shared $COMMON $TDEF -s -I$IM -o $TDIR/BetterINQ.dll \
        src/main.cpp src/inq.cpp src/hook.cpp src/config.cpp src/input.cpp src/log.cpp \
        src/ui.cpp src/gamedata.cpp src/overlay.cpp src/padfilter.cpp src/cursorfilter.cpp src/kbmfilter.cpp src/filelog.cpp src/audiodiag.cpp src/akmeter.cpp src/envinfo.cpp src/updater.cpp \
        out/obj/imgui.o out/obj/imgui_draw.o out/obj/imgui_tables.o out/obj/imgui_widgets.o \
        out/obj/imgui_impl_dx11.o out/obj/imgui_impl_dx12.o out/obj/imgui_impl_win32.o \
        -ld3d11 -ld3dcompiler -ldxgi -ldwmapi -limm32 -lgdi32 -lole32 -luuid -ldxguid -lwinhttp -lbcrypt
    ls -l $TDIR/BetterINQ.dll
fi

if [ "$WHAT" = "test" ] || [ "$WHAT" = "all" ]; then
    echo "==> tests"
    g++ -shared -O2 -static -static-libgcc -o out/chain_peer.dll tests/chain_peer.cpp
    mkdir -p out/peer && cp out/chain_peer.dll out/peer/JureiSojutsu.dll   # 冒充咒灵操术：测按插件名找
    g++ $COMMON -o out/hook_test.exe tests/hook_test.cpp src/hook.cpp
    g++ $COMMON -o out/config_test.exe tests/config_test.cpp src/config.cpp src/input.cpp
    g++ $COMMON -Isrc -o out/lang_test.exe tests/lang_test.cpp src/config.cpp src/input.cpp src/log.cpp
    g++ $COMMON -Isrc -o out/cursor_test.exe tests/cursor_test.cpp src/cursorfilter.cpp src/hook.cpp src/log.cpp
    g++ $COMMON -Isrc -o out/kbm_test.exe tests/kbm_test.cpp src/kbmfilter.cpp src/hook.cpp src/log.cpp -ldxguid
    g++ $COMMON -Isrc -o out/filelog_test.exe tests/filelog_test.cpp src/filelog.cpp src/hook.cpp src/log.cpp
    g++ $COMMON -Isrc -o out/earfix_test.exe tests/earfix_test.cpp
    # 这个测试要占用游戏的地址 0x140000000，自己得挪开
    g++ $COMMON -Wl,--image-base,0x200000000 -o out/itemgate_test.exe tests/itemgate_test.cpp src/hook.cpp src/gamedata.cpp src/config.cpp src/input.cpp src/log.cpp
    g++ $COMMON -Isrc -o out/updater_test.exe tests/updater_test.cpp src/updater.cpp src/log.cpp -lwinhttp -lbcrypt
    g++ $COMMON -Isrc -o out/akmeter_test.exe tests/akmeter_test.cpp src/akmeter.cpp src/hook.cpp src/log.cpp
    g++ $COMMON -Isrc -o out/audiodiag_test.exe tests/audiodiag_test.cpp src/audiodiag.cpp src/akmeter.cpp src/envinfo.cpp src/hook.cpp src/log.cpp -lole32
    imgui_objs
    g++ $COMMON -municode -I$IM -Isrc -o out/overlay_test.exe tests/overlay_test.cpp \
        src/overlay.cpp src/padfilter.cpp src/ui.cpp src/gamedata.cpp src/config.cpp src/input.cpp src/log.cpp src/hook.cpp \
        out/obj/imgui.o out/obj/imgui_draw.o out/obj/imgui_tables.o out/obj/imgui_widgets.o \
        out/obj/imgui_impl_dx11.o out/obj/imgui_impl_dx12.o out/obj/imgui_impl_win32.o \
        -ld3d11 -ld3dcompiler -ldxgi -ldwmapi -limm32 -lgdi32 -lole32 -lwindowscodecs -luuid -lxinput
    g++ $COMMON -municode -I$IM -Isrc -o out/overlay_dx12_test.exe tests/overlay_dx12_test.cpp \
        src/overlay.cpp src/ui.cpp src/gamedata.cpp src/config.cpp src/input.cpp src/log.cpp src/hook.cpp \
        out/obj/imgui.o out/obj/imgui_draw.o out/obj/imgui_tables.o out/obj/imgui_widgets.o \
        out/obj/imgui_impl_dx11.o out/obj/imgui_impl_dx12.o out/obj/imgui_impl_win32.o \
        -ld3d11 -ld3d12 -ld3dcompiler -ldxgi -ldwmapi -limm32 -lgdi32 -lole32 -lwindowscodecs -luuid
    g++ $COMMON -Wl,--image-base,0x200000000 -I$IM -o out/present_site_test.exe tests/present_site_test.cpp \
        src/overlay.cpp src/config.cpp src/input.cpp src/log.cpp src/hook.cpp \
        out/obj/imgui.o out/obj/imgui_draw.o out/obj/imgui_tables.o out/obj/imgui_widgets.o \
        out/obj/imgui_impl_dx11.o out/obj/imgui_impl_dx12.o out/obj/imgui_impl_win32.o \
        -ld3d11 -ld3d12 -ld3dcompiler -ldxgi -ldwmapi -limm32 -lgdi32 -lole32 -luuid
    g++ $COMMON -I$IM -Isrc -o out/ui_nav_test.exe tests/ui_nav_test.cpp src/ui.cpp src/gamedata.cpp src/config.cpp src/input.cpp src/log.cpp \
        out/obj/imgui.o out/obj/imgui_draw.o out/obj/imgui_tables.o out/obj/imgui_widgets.o out/obj/imgui_impl_dx11.o \
        -ld3d11 -ld3dcompiler
    ./out/hook_test.exe
    ./out/hook_test.exe --far
    ./out/config_test.exe
    ./out/lang_test.exe
    ./out/cursor_test.exe
    ./out/kbm_test.exe
    ./out/filelog_test.exe
    ./out/audiodiag_test.exe
    ./out/akmeter_test.exe
    ./out/earfix_test.exe
    ./out/itemgate_test.exe
    ./out/updater_test.exe
    ./out/overlay_test.exe "$(cygpath -w "$PWD/out")"
    ./out/overlay_dx12_test.exe "$(cygpath -w "$PWD/out")"
    ./out/present_site_test.exe
    ./out/ui_nav_test.exe
fi
