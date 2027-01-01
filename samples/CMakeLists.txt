# CMakeLists.txt for lxa samples (m68k-amigaos)
# This builds the samples in samples/ and the test programs, for the tests only:
# neither is installed (Task S27).

# Only build if we have the cross-compiler
if(NOT M68K_GCC)
    return()
endif()

# Toolchain paths
if(NOT DEFINED M68K_PREFIX)
    set(M68K_PREFIX "/opt/amiga")
endif()
set(M68K_GCC_BIN "${M68K_PREFIX}/bin/m68k-amigaos-gcc")

# Common compiler flags for all samples
set(SAMPLES_CFLAGS
    -march=68000
    -mcpu=68000
    -O2
    -Wall
    -Wno-address
    -Wno-array-bounds
    -Wno-format
    -Wno-implicit-function-declaration
    -Wno-incompatible-pointer-types
    -Wno-int-conversion
    -Wno-main
    -Wno-missing-braces
    -Wno-parentheses
    -Wno-pointer-sign
    -Wno-unused-function
    -Wno-unused-variable
    -I${M68K_PREFIX}/m68k-amigaos/include
    -I${M68K_PREFIX}/m68k-amigaos/sys-include
    -I${CMAKE_CURRENT_SOURCE_DIR}/../src/include
)

# Common linker flags; the libraries come from link_amiga() (src/alib)
set(SAMPLES_LDFLAGS -mcrt=nix20)

# Create output directory
file(MAKE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/Samples)

# === Samples ===
# format: directory|filename|output_name
set(SAMPLES_LIST
    "exec|simpletask|SimpleTask"
    "exec|signals|Signals"
    "exec|semaphore|Semaphore"
    "exec|port1|Port1"
    "exec|port2|Port2"
    "exec|buildlist|BuildList"
    "exec|allocate|Allocate"
    "exec|allocentry|AllocEntry"
    "exec|deviceuse|DeviceUse"
    "exec|timersoftint|TimerSoftInt"
    "exec|tasklist|TaskList"
    "graphics|RGBBoxes|RGBBoxes"
    "graphics|clipping|Clipping"
    "graphics|availfonts|AvailFonts"
    "graphics|measuretext|MeasureText"
    "graphics|wbclone|WBClone"
    "intuition|openwindowtags|OpenWindowTags"
    "intuition|simplegad|SimpleGad"
    "intuition|updatestrgad|UpdateStrGad"
    "intuition|intuitext|IntuiText"
    "intuition|simpleimage|SimpleImage"
    "intuition|shadowborder|ShadowBorder"
    "intuition|easyintuition|EasyIntuition"
    "intuition|simplemenu|SimpleMenu"
    "intuition|easyrequest|EasyRequest"
    "intuition|simplegtgadget|SimpleGTGadget"
    "intuition|menulayout|MenuLayout"
    "intuition|gadtoolsmenu|GadToolsMenu"
    "intuition|gadtoolsgadgets|GadToolsGadgets"
    "intuition|mousetest|MouseTest"
    "intuition|rawkey|RawKey"
    "intuition|typeline|TypeLine"
    "intuition|custompointer|CustomPointer"
    "intuition|clonescreen|CloneScreen"
    "intuition|talk2boopsi|Talk2Boopsi"
    "intuition|backingstoretest|BackingStoreTest"
    "intuition|zoomwindow|ZoomWindow"
    "intuition|layerbackfilltest|LayerBackFillTest"
    "intuition|propgadget|PropGadget"
    "intuition|gadgetdisabled|GadgetDisabled"
    "intuition|setwindowtitles|SetWindowTitles"
    "devices|simpletimer|SimpleTimer"
    "devices|askkeymap|AskKeymap"
    "utility|tag1|Tag1"
    "utility|hooks1|Hooks1"
    "utility|istr|IStr"
    "utility|a2d|A2D"
    "utility|uptime|Uptime"
    "math|ffpexample|FFPExample"
    "math|ffptrans|FFPTrans"
    "math|ieeedpexample|IEEEDPExample"
    "iffparse|sift|Sift"
    "expansion|findboards|FindBoards"
    "asl|filereq|FileReq"
    "asl|fontreq|FontReq"
    "asl|screenmodereq|ScreenModeReq"
)

# === Tests ===
# format: directory|filename|output_name
set(TESTS_LIST
    "../tests/exec/taskpri|main|Tests/Exec/TaskPri"
    "../tests/exec/lists|main|Tests/Exec/Lists"
    "../tests/exec/memory|main|Tests/Exec/Memory"
    "../tests/exec/msgport|main|Tests/Exec/MsgPort"
    "../tests/exec/multitask|main|Tests/Exec/Multitask"
    "../tests/exec/rawdofmt|main|Tests/Exec/RawDoFmt"
    "../tests/exec/resources|main|Tests/Exec/Resources"
    "../tests/exec/signal_pingpong|main|Tests/Exec/SignalPingPong"
    "../tests/exec/signals|main|Tests/Exec/Signals"
    "../tests/exec/sync|main|Tests/Exec/Sync"
    "../tests/exec/null_safety|main|Tests/Exec/NullSafety"
    "../tests/exec/tasks|main|Tests/Exec/Tasks"
    "../tests/exec/library|main|Tests/Exec/Library"
    "../tests/exec/library_lxa|main|Tests/Exec/LibraryLxa"
    "../tests/exec/libload|main|Tests/Exec/LibLoad"
    "../tests/exec/allmemory|main|Tests/Exec/AllMemory"
    "../tests/intuition/menurefresh|main|Tests/Intuition/MenuRefresh"
    "../tests/intuition/menustress|main|Tests/Intuition/MenuStress"
    "../tests/intuition/screenstress|main|Tests/Intuition/ScreenStress"
    "../tests/intuition/closebusy|main|Tests/Intuition/CloseBusy"
    "../tests/intuition/disturb|main|Tests/Intuition/Disturb"
    "../tests/intuition/dmlayer|main|Tests/Intuition/DmLayer"
    "../tests/intuition/starve|main|Tests/Intuition/Starve"
    "../tests/intuition/lockstress|main|Tests/Intuition/LockStress"
    "../tests/exec/exec_verify|main|Tests/Exec/ExecVerify"
    "../tests/exec/interrupts|main|Tests/Exec/Interrupts"
    "../tests/exec/stub_probe|main|Tests/Exec/StubProbe"
    "../tests/exec/traps|main|Tests/Exec/Traps"
    "../tests/exec/libident|main|Tests/Exec/LibIdent"
    "../tests/dos/laterace|main|Tests/Dos/LateRace"
    "../tests/dos/discardcost|main|Tests/Dos/DiscardCost"
    "../tests/dos/chario|main|Tests/Dos/CharIO"
    "../tests/console/conbuf|main|Tests/Console/ConBuf"
    "../tests/console/conrepair|main|Tests/Console/ConRepair"
    "../tests/dos/stdin_eof|main|Tests/Dos/StdinEOF"
    "../tests/dos/stubborn|main|Tests/Dos/Stubborn"
    "../tests/dos/nofastmem|main|Tests/Dos/NoFastMem"
    "../tests/dos/copyvars_memory|main|Tests/Dos/CopyVarsMemory"
    "../tests/dos/con_diskinfo|main|Tests/Dos/ConDiskInfo"
    "../tests/dos/runscript|main|Tests/Dos/RunScript"
    "../tests/intuition/menu_active|main|Tests/Intuition/MenuActive"
    "../tests/intuition/wb_mode|main|Tests/Intuition/WBMode"
    "../tests/dos/createdir|main|Tests/Dos/CreateDir"
    "../tests/dos/fhutils|main|Tests/Dos/FHUtils"
    "../tests/dos/fileio|main|Tests/Dos/FileIO"
    "../tests/dos/helloworld|main|Tests/Dos/HelloWorld"
    "../tests/dos/lock_shared|main|Tests/Dos/LockShared"
    "../tests/dos/matchfirst|main|Tests/Dos/MatchFirst"
    "../tests/dos/path_navigation|main|Tests/Dos/PathNavigation"
    "../tests/dos/pathutils|main|Tests/Dos/PathUtils"
    "../tests/dos/patterns|main|Tests/Dos/Patterns"
    "../tests/dos/process_advanced|main|Tests/Dos/ProcessAdvanced"
    "../tests/dos/readargs_empty|main|Tests/Dos/ReadArgsEmpty"
    "../tests/dos/readargs_full|main|Tests/Dos/ReadArgsFull"
    "../tests/dos/vprintf|main|Tests/Dos/VPrintf"
    "../tests/dos/delete_rename|main|Tests/Dos/DeleteRename"
    "../tests/dos/dir_enum|main|Tests/Dos/DirEnum"
    "../tests/dos/examine_edge|main|Tests/Dos/ExamineEdge"
    "../tests/dos/fileio_advanced|main|Tests/Dos/FileIOAdvanced"
    "../tests/dos/softlink|main|Tests/Dos/SoftLink"
    "../tests/dos/fileio_errors|main|Tests/Dos/FileIOErrors"
    "../tests/dos/lock_examine|main|Tests/Dos/LockExamine"
    "../tests/dos/lockrecord|main|Tests/Dos/LockRecord"
    "../tests/dos/lockrecords|main|Tests/Dos/LockRecords"
    "../tests/dos/unlockrecord|main|Tests/Dos/UnLockRecord"
    "../tests/dos/unlockrecords|main|Tests/Dos/UnLockRecords"
    "../tests/dos/splitname|main|Tests/Dos/SplitName"
    "../tests/dos/changemode|main|Tests/Dos/ChangeMode"
    "../tests/dos/samedevice|main|Tests/Dos/SameDevice"
    "../tests/dos/errorreport|main|Tests/Dos/ErrorReport"
    "../tests/dos/errorreport_long|main|Tests/Dos/ErrorReportLong"
    "../tests/dos/getconsoletask|main|Tests/Dos/GetConsoleTask"
    "../tests/dos/setconsoletask|main|Tests/Dos/SetConsoleTask"
    "../tests/dos/getfilesystask|main|Tests/Dos/GetFileSysTask"
    "../tests/dos/getargstr|main|Tests/Dos/GetArgStr"
    "../tests/dos/cliinitnewcli|main|Tests/Dos/CliInitNewcli"
    "../tests/dos/cliinitrun|main|Tests/Dos/CliInitRun"
    "../tests/dos/setargstr|main|Tests/Dos/SetArgStr"
    "../tests/dos/setfilesystask|main|Tests/Dos/SetFileSysTask"
    "../tests/dos/remdosentry|main|Tests/Dos/RemDosEntry"
    "../tests/dos/adddosentry|main|Tests/Dos/AddDosEntry"
    "../tests/dos/makedosentry|main|Tests/Dos/MakeDosEntry"
    "../tests/dos/freedosentry|main|Tests/Dos/FreeDosEntry"
    "../tests/dos/addsegment|main|Tests/Dos/AddSegment"
    "../tests/dos/readitem|main|Tests/Dos/ReadItem"
    "../tests/dos/format|main|Tests/Dos/Format"
    "../tests/dos/relabel|main|Tests/Dos/Relabel"
    "../tests/dos/inhibit|main|Tests/Dos/Inhibit"
    "../tests/dos/addbuffers|main|Tests/Dos/AddBuffers"
    "../tests/dos/setowner|main|Tests/Dos/SetOwner"
    "../tests/dos/lock_leak|main|Tests/Dos/LockLeak"
    "../tests/dos/rename_open|main|Tests/Dos/RenameOpen"
    "../tests/dos/seek_console|main|Tests/Dos/SeekConsole"
    "../tests/dos/special_chars|main|Tests/Dos/SpecialChars"
    "../tests/dos/unloadseg|main|Tests/Dos/UnLoadSeg"
    "../tests/dos/dosobject|main|Tests/Dos/DosObject"
    "../tests/dos/case_path|main|Tests/Dos/CasePath"
    "../tests/dos/assign_notify|main|Tests/Dos/AssignNotify"
    "../tests/dos/bufferedio|main|Tests/Dos/BufferedIO"
    "../tests/dos/loadseg_runtime|main|Tests/Dos/LoadSegRuntime"
    "../tests/dos/loader_child|main|Tests/Dos/LoaderChild"
    "../tests/commands/assign|main|Tests/Commands/Assign"
    "../tests/commands/avail|main|Tests/Commands/Avail"
    "../tests/commands/break_cmd|main|Tests/Commands/Break"
    "../tests/commands/copy|main|Tests/Commands/Copy"
    "../tests/commands/delete|main|Tests/Commands/Delete"
    "../tests/commands/dir|main|Tests/Commands/Dir"
    "../tests/commands/eval|main|Tests/Commands/Eval"
    "../tests/commands/filenote|main|Tests/Commands/FileNote"
    "../tests/commands/join|main|Tests/Commands/Join"
    "../tests/commands/list|main|Tests/Commands/List"
    "../tests/commands/makedir|main|Tests/Commands/MakeDir"
    "../tests/commands/protect|main|Tests/Commands/Protect"
    "../tests/commands/rename|main|Tests/Commands/Rename"
    "../tests/commands/run|main|Tests/Commands/run_test"
    "../tests/commands/search|main|Tests/Commands/Search"
    "../tests/commands/setenv|main|Tests/Commands/SetEnv"
    "../tests/commands/sort|main|Tests/Commands/Sort"
    "../tests/commands/status|main|Tests/Commands/Status"
    "../tests/commands/syscmd|main|Tests/Commands/SysCmd"
    "../tests/commands/type|main|Tests/Commands/Type"
    "../tests/graphics/alloc_raster|main|Tests/Graphics/AllocRaster"
    "../tests/graphics/alloc_bitmap|main|Tests/Graphics/AllocBitMap"
    "../tests/graphics/area_ellipse|main|Tests/Graphics/AreaEllipse"
    "../tests/graphics/area_fill|main|Tests/Graphics/AreaFill"
    "../tests/graphics/area_guard|main|Tests/Graphics/AreaGuard"
    "../tests/graphics/blt_bitmap|main|Tests/Graphics/BltBitMap"
    "../tests/graphics/blitter_queue|main|Tests/Graphics/BlitterQueue"
    "../tests/graphics/blt_bitmap_rastport|main|Tests/Graphics/BltBitMapRastPort"
    "../tests/graphics/blt_mask|main|Tests/Graphics/BltMaskBitMapRastPort"
    "../tests/graphics/bitmap_utils|main|Tests/Graphics/BitMapUtils"
    "../tests/graphics/bltpattern|main|Tests/Graphics/BltPattern"
    "../tests/graphics/clipblit|main|Tests/Graphics/ClipBlit"
    "../tests/graphics/colors_pens|main|Tests/Graphics/ColorsPens"
    "../tests/graphics/copper|main|Tests/Graphics/Copper"
    "../tests/graphics/draw_ellipse|main|Tests/Graphics/DrawEllipse"
    "../tests/graphics/display_viewport|main|Tests/Graphics/DisplayViewPort"
    "../tests/graphics/diskfont_contents|main|Tests/Graphics/DiskfontContents"
    "../tests/graphics/diskfont_ext|main|Tests/Graphics/DiskfontExt"
    "../tests/graphics/flood|main|Tests/Graphics/Flood"
    "../tests/graphics/hw_blitter|main|Tests/Graphics/HwBlitter"
    "../tests/graphics/init_bitmap|main|Tests/Graphics/InitBitMap"
    "../tests/graphics/init_rastport|main|Tests/Graphics/InitRastPort"
    "../tests/graphics/layer_clipping|main|Tests/Graphics/LayerClipping"
    "../tests/graphics/line_draw|main|Tests/Graphics/LineDraw"
    "../tests/graphics/monitor_list|main|Tests/Graphics/MonitorList"
    "../tests/graphics/pen_state|main|Tests/Graphics/PenState"
    "../tests/graphics/pixel_array8|main|Tests/Graphics/PixelArray8"
    "../tests/intuition/screen_front|main|Tests/Intuition/ScreenFront"
    "../tests/intuition/depth_order|main|Tests/Intuition/DepthOrder"
    "../tests/graphics/rtg_screen|main|Tests/Graphics/RtgScreen"
    "../tests/graphics/pixel_ops|main|Tests/Graphics/PixelOps"
    "../tests/graphics/polydraw|main|Tests/Graphics/PolyDraw"
    "../tests/graphics/rect_fill|main|Tests/Graphics/RectFill"
    "../tests/graphics/fill_edges|main|Tests/Graphics/FillEdges"
    "../tests/graphics/regions|main|Tests/Graphics/Regions"
    "../tests/graphics/regions_ext|main|Tests/Graphics/RegionsExt"
    "../tests/graphics/sprites_gels|main|Tests/Graphics/SpritesGels"
    "../tests/graphics/rpattrs|main|Tests/Graphics/RPAttrs"
    "../tests/graphics/ellipse_ends|main|Tests/Graphics/EllipseEnds"
    "../tests/graphics/set_rast|main|Tests/Graphics/SetRast"
    "../tests/graphics/text_extent|main|Tests/Graphics/TextExtent"
    "../tests/graphics/text_render|main|Tests/Graphics/TextRender"
    "../tests/graphics/text_small|main|Tests/Graphics/TextSmall"
    "../tests/gadtools/context_refresh|main|Tests/GadTools/ContextRefresh"
    "../tests/gadtools/drawbevelbox|main|Tests/GadTools/DrawBevelBox"
    "../tests/gadtools/gadget_attrs|main|Tests/GadTools/GadgetAttrs"
    "../tests/gadtools/message_filters|main|Tests/GadTools/MessageFilters"
    "../tests/gadtools/menu_api|main|Tests/GadTools/MenuAPI"
    "../tests/intuition/boopsi|main|Tests/Intuition/BOOPSI"
    "../tests/intuition/boopsi_ic|main|Tests/Intuition/BOOPSI_IC"
    "../tests/intuition/drawing_helpers|main|Tests/Intuition/DrawingHelpers"
    "../tests/intuition/gadget_click|main|Tests/Intuition/GadgetClick"
    "../tests/intuition/display_alert|main|Tests/Intuition/DisplayAlert"
    "../tests/intuition/gadget_refresh|main|Tests/Intuition/GadgetRefresh"
    "../tests/intuition/gadgetclass|main|Tests/Intuition/GadgetClass"
    "../tests/intuition/custgad_input|main|Tests/Intuition/CustGadInput"
    "../tests/intuition/gadclass_input|main|Tests/Intuition/GadClassInput"
    "../tests/intuition/idcmp|main|Tests/Intuition/IDCMP"
    "../tests/intuition/idcmp_deltamove|main|Tests/Intuition/IDCMPDeltaMove"
    "../tests/intuition/idcmp_gfxbase_fields|main|Tests/Intuition/GfxBaseFields"
    "../tests/intuition/idcmp_input|main|Tests/Intuition/IDCMPInput"
    "../tests/intuition/idcmp_menuverify|main|Tests/Intuition/IDCMPMenuVerify"
    "../tests/intuition/idcmp_reqset|main|Tests/Intuition/IDCMPReqSet"
    "../tests/intuition/idcmp_sizeverify|main|Tests/Intuition/IDCMPSizeVerify"
    "../tests/intuition/dragstress|main|Tests/Intuition/DragStress"
    "../tests/intuition/dragtap|main|Tests/Intuition/DragTap"
    "../tests/intuition/invalid_args|main|Tests/Intuition/InvalidArgs"
    "../tests/intuition/menu_select|main|Tests/Intuition/MenuSelect"
    "../tests/intuition/menu_strip|main|Tests/Intuition/MenuStrip"
    "../tests/intuition/pointer_input|main|Tests/Intuition/PointerInput"
    "../tests/intuition/requester_basic|main|Tests/Intuition/RequesterBasic"
    "../tests/intuition/screen_basic|main|Tests/Intuition/ScreenBasic"
    "../tests/intuition/screen_manipulation|main|Tests/Intuition/ScreenManipulation"
    "../tests/intuition/validation_test|main|Tests/Intuition/Validation"
    "../tests/intuition/window_basic|main|Tests/Intuition/WindowBasic"
    "../tests/intuition/window_manipulation|main|Tests/Intuition/WindowManipulation"
    "../tests/console/csi_cursor|main|Tests/Console/csi_cursor"
    "../tests/console/csi_unit|main|Tests/Console/csi_unit"
    "../tests/console/sgr_unit|main|Tests/Console/sgr_unit"
    "../tests/console/keymap_unit|main|Tests/Console/keymap_unit"
    "../tests/console/raw_events_unit|main|Tests/Console/raw_events_unit"
    "../tests/console/idcmp_console|main|Tests/Console/idcmp_console"
    "../tests/console/scrollback_unit|main|Tests/Console/scrollback_unit"
    "../tests/console/close_order|main|Tests/Console/close_order"
    "../tests/console/drag_write|main|Tests/Console/drag_write"
    "../tests/console/con_handler|main|Tests/Console/con_handler"
    "../tests/dos/setmode|main|Tests/Console/setmode"
    "../tests/console/kp2_test|main|Tests/Console/kp2_test"
    "../tests/console/input_inject|main|Tests/Console/input_inject"
    "../tests/console/typing|main|Tests/Console/typing"
    "../tests/console/textspeed|main|Tests/Console/textspeed"
    "../tests/console/colorspeed|main|Tests/Console/colorspeed"
    "../tests/console/input_console|main|Tests/Console/input_console"
    "../tests/console_advanced|main|Tests/ConsoleAdvanced/console_advanced"
    "../tests/devices/clipboard|main|Tests/Devices/Clipboard"
    "../tests/devices/console_async|main|Tests/Devices/ConsoleAsync"
    "../tests/devices/timer|main|Tests/Devices/Timer"
    "../tests/devices/timer_async|main|Tests/Devices/TimerAsync"
    "../tests/devices/vclock|main|Tests/Devices/VClock"
    "../tests/devices/ciaclock|main|Tests/Devices/CIAClock"
    "../tests/devices/playsound|main|Tests/Devices/PlaySound"
    "../tests/devices/input|main|Tests/Devices/Input"
    "../tests/dos/shell_window|main|Tests/Dos/ShellWindow"
    "../tests/devices/input_swallow|main|Tests/Devices/InputSwallow"
    "../tests/devices/mouse_hardware|main|Tests/Devices/MouseHardware"
    "../tests/devices/keyreg|main|Tests/Devices/KeyReg"
    "../tests/commodities/exchange_gate|main|Tests/Commodities/ExchangeGate"
    "../tests/devices/keyboard|main|Tests/Devices/Keyboard"
    "../tests/devices/narrator|main|Tests/Devices/Narrator"
    "../tests/devices/gameport|main|Tests/Devices/Gameport"
    "../tests/devices/printer|main|Tests/Devices/Printer"
    "../tests/devices/printer_peer|main|Tests/Devices/PrinterPeer"
    "../tests/devices/parallel|main|Tests/Devices/Parallel"
    "../tests/devices/parallel_loopback|main|Tests/Devices/ParallelLoopback"
    "../tests/devices/ramdrive|main|Tests/Devices/Ramdrive"
    "../tests/devices/scsi|main|Tests/Devices/Scsi"
    "../tests/devices/serial|main|Tests/Devices/Serial"
    "../tests/layers/cliprects|main|Tests/Layers/ClipRects"
    "../tests/layers/core_ops|main|Tests/Layers/CoreOps"
    "../tests/layers/layer_info|main|Tests/Layers/LayerInfo"
    "../tests/layers/locking|main|Tests/Layers/Locking"
    "../tests/layers/scroll_layer|main|Tests/Layers/ScrollLayer"
    "../tests/layers/tag_layers|main|Tests/Layers/TagLayers"
    "../tests/layers/visibility|main|Tests/Layers/Visibility"
    "../tests/layers/visibility_v45|main|Tests/Layers/VisibilityV45"
    "../tests/layers/update_rearrange|main|Tests/Layers/UpdateRearrange"
    "../tests/layers/low_memory|main|Tests/Layers/LowMemory"
    "../tests/layers/smart_refresh|main|Tests/Layers/SmartRefresh"
    "../tests/shell/alias|main|Tests/Shell/Alias/Test"
    "../tests/shell/controlflow|main|Tests/Shell/ControlFlow/Test"
    "../tests/shell/script|main|Tests/Shell/Script/Test"
    "../tests/shell/variables|main|Tests/Shell/Variables/Test"
    "../tests/workbench/appobjects|main|Tests/Workbench/AppObjects"
    "../tests/workbench/appobjectsv44|main|Tests/Workbench/AppObjectsV44"
    "../tests/icon/diskobject|main|Tests/Icon/DiskObject"
    "../tests/icon/tooltype|main|Tests/Icon/ToolType"
    "../tests/icon/iconv44|main|Tests/Icon/IconV44"
    "../tests/iffparse/basic|main|Tests/IffParse/Basic"
    "../tests/stress/filesystem|main|Tests/Stress/Filesystem"
    "../tests/stress/memory|main|Tests/Stress/Memory"
    "../tests/stress/tasks|main|Tests/Stress/Tasks"
    "../tests/apps/sysinfo|main|Tests/Apps/SysInfo"
    "../tests/apps/kickpascal2|main|Tests/Apps/KickPascal2"
    "../tests/exec/mathffp|main|Tests/Exec/MathFFP"
    "../tests/exec/mathieeesingbas|main|Tests/Exec/MathIeeeSingBas"
    "../tests/exec/mathieeesingbas_muldiv|main|Tests/Exec/MathIeeeSingBasMulDiv"
    "../tests/exec/mathieeedoubtrans|main|Tests/Exec/MathIeeeDoubTrans"
    "../tests/exec/locale|main|Tests/Exec/Locale"
    "../tests/exec/keymap|main|Tests/Exec/Keymap"
    "../tests/devices/trackdisk|main|Tests/Devices/Trackdisk"
    "../tests/devices/audio|main|Tests/Devices/Audio"
    "../tests/exec/struct_offsets|main|Tests/Exec/StructOffsets"
    "../tests/exec/exec_misc|main|Tests/Exec/ExecMisc"
    "../tests/exec/holdmemory|main|Tests/Exec/HoldMemory"
    "../tests/asl/filerequest|main|Tests/asl/filerequest"
    "../tests/asl/screenmoderequest|main|Tests/asl/screenmoderequest"
    "../tests/utility/tagitems|main|Tests/Utility/TagItems"
    "../tests/expansion/configdev_chain|main|Tests/Expansion/ConfigDevChain"
    "../tests/expansion/mem_config|main|Tests/Expansion/MemConfig"
    "../tests/expansion/board_config|main|Tests/Expansion/BoardConfig"
    "../tests/expansion/dos_binding|main|Tests/Expansion/DosBinding"
    "../tests/datatypes/test_basic|main|Tests/Datatypes/Basic"
)

# === Copy Test Data Files ===
file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/../tests/iffparse/basic/test.iff" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/Samples/Tests/IffParse")
file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/../tests/shell/alias/script.txt" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/Samples/Tests/Shell/Alias")
file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/../tests/shell/controlflow/script.txt" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/Samples/Tests/Shell/ControlFlow")
file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/../tests/shell/script/script.txt" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/Samples/Tests/Shell/Script")
file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/../tests/shell/variables/script.txt" DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/Samples/Tests/Shell/Variables")

foreach(sample_info ${SAMPLES_LIST})
    string(REPLACE "|" ";" args ${sample_info})
    list(GET args 0 dir)
    list(GET args 1 filename)
    list(GET args 2 output_name)

    set(src "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/${filename}.c")
    set(output "${CMAKE_CURRENT_BINARY_DIR}/Samples/${output_name}")
    
    link_amiga(link ${output} nix20)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${M68K_GCC_BIN} ${SAMPLES_CFLAGS} ${SAMPLES_LDFLAGS} -MD -MF ${output}.d -o ${output} ${src} ${link}
        DEPENDS ${src} ${ALIB_LIBRARY}
        DEPFILE ${output}.d
        COMMENT "Building Sample: ${output_name}"
    )
    
    list(APPEND ALL_SAMPLES ${output})
endforeach()

foreach(test_info ${TESTS_LIST})
    string(REPLACE "|" ";" args ${test_info})
    list(GET args 0 dir)
    list(GET args 1 filename)
    list(GET args 2 output_name)

    set(src "${CMAKE_CURRENT_SOURCE_DIR}/${dir}/${filename}.c")
    set(output "${CMAKE_CURRENT_BINARY_DIR}/Samples/${output_name}")
    
    # Ensure directory exists for output
    get_filename_component(output_dir ${output} DIRECTORY)
    file(MAKE_DIRECTORY ${output_dir})

    link_amiga(link ${output} nix20)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${M68K_GCC_BIN} ${SAMPLES_CFLAGS} ${SAMPLES_LDFLAGS} -MD -MF ${output}.d -o ${output} ${src} ${link}
        DEPENDS ${src} ${ALIB_LIBRARY}
        DEPFILE ${output}.d
        COMMENT "Building Test: ${output_name}"
    )
    
    list(APPEND ALL_SAMPLES ${output})
endforeach()

# === API conformance probes (Phase 222) ===
# tests/probes/<lib>/<name>.c -> SYS:Tests/Probes/<lib>/<name>; expected
# output (tests/probes/<lib>/<name>.ref.out) comes from real AmigaOS 3.1.
file(GLOB PROBE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../tests/probes/*/*.c")
foreach(src ${PROBE_SOURCES})
    get_filename_component(name ${src} NAME_WE)
    get_filename_component(libdir ${src} DIRECTORY)
    get_filename_component(lib ${libdir} NAME)
    set(output "${CMAKE_CURRENT_BINARY_DIR}/Samples/Tests/Probes/${lib}/${name}")
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Samples/Tests/Probes/${lib}")
    link_amiga(link ${output} nix20)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${M68K_GCC_BIN} ${SAMPLES_CFLAGS} -I${CMAKE_CURRENT_SOURCE_DIR}/../tests/probes
                ${SAMPLES_LDFLAGS} -MD -MF ${output}.d -o ${output} ${src} ${link}
        DEPENDS ${src} ${ALIB_LIBRARY} ${CMAKE_CURRENT_SOURCE_DIR}/../tests/probes/probe.h
        DEPFILE ${output}.d
        COMMENT "Building Probe: ${lib}/${name}"
    )
    list(APPEND ALL_SAMPLES ${output})
endforeach()

# === Rendering conformance gallery (Phase 223) ===
# tests/gallery/<name>.c -> SYS:Tests/Gallery/<Output>; pages are compared with
# real AmigaOS 3.1 by tests/scenarios/gallery-*.yaml.
set(GALLERY_LIST
    "chrome|Chrome"
    "gtkinds|GT"
    "menus|Menus"
    "menubox|MenuBox"
    "requesters|Req"
    "sysimages|SysI"
    "frames|Frames"
    "screen|Screen"
    "prefs|Prefs"
    "asl|Asl"
    "aslfile|AslFile"
    "rtgreq|RtgReq"
    "colorfont|ColorFont"
)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Samples/Tests/Gallery")
foreach(gallery_info ${GALLERY_LIST})
    string(REPLACE "|" ";" args ${gallery_info})
    list(GET args 0 filename)
    list(GET args 1 output_name)
    set(src "${CMAKE_CURRENT_SOURCE_DIR}/../tests/gallery/${filename}.c")
    set(output "${CMAKE_CURRENT_BINARY_DIR}/Samples/Tests/Gallery/${output_name}")
    link_amiga(link ${output} nix20)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${M68K_GCC_BIN} ${SAMPLES_CFLAGS} ${SAMPLES_LDFLAGS} -o ${output} ${src} ${link}
        DEPENDS ${src} ${ALIB_LIBRARY} ${CMAKE_CURRENT_SOURCE_DIR}/../tests/gallery/gallery.h
        COMMENT "Building Gallery page: ${output_name}"
    )
    list(APPEND ALL_SAMPLES ${output})
endforeach()

# === lxa on the command line and the shared clipboard (Phases 276, 261) ===
# tests/cli/test_*.py run them; they tell how lxa treats Linux, so there is
# nothing to compare with AmigaOS 3.1.
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Samples/Tests/Cli")
foreach(name clitool cliptool pointertool)
    set(output "${CMAKE_CURRENT_BINARY_DIR}/Samples/Tests/Cli/${name}")
    set(src "${CMAKE_CURRENT_SOURCE_DIR}/../tests/cli/${name}.c")
    link_amiga(link ${output} nix20)
    add_custom_command(
        OUTPUT ${output}
        COMMAND ${M68K_GCC_BIN} ${SAMPLES_CFLAGS} ${SAMPLES_LDFLAGS} -o ${output} ${src} ${link}
        DEPENDS ${src} ${ALIB_LIBRARY}
        COMMENT "Building Test: Tests/Cli/${name}"
    )
    list(APPEND ALL_SAMPLES ${output})
endforeach()
set(output "${CMAKE_CURRENT_BINARY_DIR}/Samples/Tests/Cli/foreigndev")
set(src "${CMAKE_CURRENT_SOURCE_DIR}/../tests/cli/foreigndev.c")
link_amiga(link ${output} newlib)
add_custom_command(
    OUTPUT ${output}
    COMMAND ${M68K_GCC_BIN} -m68000 -O2 -fno-builtin -fno-toplevel-reorder -nostdlib -nostartfiles -s -Wall -Werror
            -o ${output} ${src} ${link}
    DEPENDS ${src}
    COMMENT "Building Test: Tests/Cli/foreigndev"
)
list(APPEND ALL_SAMPLES ${output})

# === Shell parity scripts (Phase 221) ===
# tests/shell_parity/<name>.script runs as "SYS:Tests/ShellParity/Run <name>"
# on lxa and on real AmigaOS 3.1; expected output: <name>.ref.out.
set(SHELL_PARITY_DIR "${CMAKE_CURRENT_BINARY_DIR}/Samples/Tests/ShellParity")
file(MAKE_DIRECTORY "${SHELL_PARITY_DIR}")
link_amiga(link "${SHELL_PARITY_DIR}/Run" nix20)
add_custom_command(
    OUTPUT "${SHELL_PARITY_DIR}/Run"
    COMMAND ${M68K_GCC_BIN} ${SAMPLES_CFLAGS} ${SAMPLES_LDFLAGS} -o "${SHELL_PARITY_DIR}/Run"
            "${CMAKE_CURRENT_SOURCE_DIR}/../tests/shell_parity/runner.c" ${link}
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../tests/shell_parity/runner.c" ${ALIB_LIBRARY}
    COMMENT "Building Test: Tests/ShellParity/Run"
)
list(APPEND ALL_SAMPLES "${SHELL_PARITY_DIR}/Run")
file(GLOB SHELL_PARITY_FILES CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/../tests/shell_parity/*.script"
     "${CMAKE_CURRENT_SOURCE_DIR}/../tests/shell_parity/fixtures/*")
foreach(f ${SHELL_PARITY_FILES})
    get_filename_component(fname ${f} NAME)
    get_filename_component(fdir ${f} DIRECTORY)
    get_filename_component(fdirname ${fdir} NAME)
    if(fdirname STREQUAL "fixtures")
        set(dst "${SHELL_PARITY_DIR}/fixtures/${fname}")
    else()
        set(dst "${SHELL_PARITY_DIR}/${fname}")
    endif()
    add_custom_command(
        OUTPUT ${dst}
        COMMAND ${CMAKE_COMMAND} -E copy ${f} ${dst}
        DEPENDS ${f}
    )
    list(APPEND ALL_SAMPLES ${dst})
endforeach()

# Custom target to build all samples
add_custom_target(lxa-samples ALL DEPENDS ${ALL_SAMPLES})
list_amiga(samples ${ALL_SAMPLES})

# Add dependency to ensure samples are built
add_dependencies(lxa-samples lxa.rom alib)
