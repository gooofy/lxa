# CMakeLists.txt for lxa test drivers
#
# Test drivers are host-side C++ programs that use liblxa and Google Test
# to control the emulator programmatically for automated testing.

# Only build test drivers if liblxa is available
if(NOT TARGET liblxa)
    message(WARNING "liblxa not found, test drivers will not be built")
    return()
endif()

# Every checkout has its own captures (not in git)
add_compile_definitions(LXA_SCREENSHOTS_DIR="${CMAKE_SOURCE_DIR}/screenshots/lxa-tests")
# where a relative LXA_TEST_LOOK begins (lxa_test.h)
add_compile_definitions(LXA_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
# LXA_PREFIX of the drivers: an empty directory instead of the user's ~/.lxa
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/prefix")
add_compile_definitions(LXA_TEST_PREFIX="${CMAKE_CURRENT_BINARY_DIR}/prefix")

# Common settings for Google Test drivers
function(add_gtest_driver_target NAME)
    add_executable(${NAME} ${NAME}.cpp)
    target_link_libraries(${NAME} PRIVATE 
        liblxa
        # GTEST_LINK_LIBRARIES keeps the pkg-config -L<dir>, which a plain
        # -lgtest lacks when gtest is outside the default linker path (Homebrew).
        ${GTEST_LINK_LIBRARIES}
        pthread
    )
    target_include_directories(${NAME} PRIVATE
        ${CMAKE_SOURCE_DIR}/src/lxa
        ${GTEST_INCLUDE_DIRS}
    )
    target_compile_options(${NAME} PRIVATE ${GTEST_CFLAGS})
    set_target_properties(${NAME} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests/drivers
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
    )
endfunction()

# Tests that start lxa or programs of the host run in front of a stand-in for the
# user's session and fail when one of them connects to it.
find_package(Python3 QUIET COMPONENTS Interpreter)
set(session)
if(Python3_FOUND)
    set(session ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/cli/session.py)
endif()

function(add_gtest_driver_shard TEST_NAME TARGET_NAME)
    set(options)
    set(oneValueArgs FILTER TIMEOUT)
    cmake_parse_arguments(SHARD "${options}" "${oneValueArgs}" "" ${ARGN})

    set(test_command ${session} $<TARGET_FILE:${TARGET_NAME}>)
    if(SHARD_FILTER)
        list(APPEND test_command --gtest_filter=${SHARD_FILTER})
    endif()

    add_test(NAME ${TEST_NAME}
        COMMAND ${test_command}
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
    )

    set(test_properties LABELS "gtest")
    # Default timeout 180s — LOG_INFO builds run real m68k work so
    # wall-clock time is longer than the old LOG_DEBUG builds.
    if(NOT SHARD_TIMEOUT)
        set(SHARD_TIMEOUT 180)
    endif()
    list(APPEND test_properties TIMEOUT ${SHARD_TIMEOUT})

    set_tests_properties(${TEST_NAME} PROPERTIES ${test_properties})
endfunction()

function(add_gtest_driver NAME)
    add_gtest_driver_target(${NAME})
    add_gtest_driver_shard(${NAME} ${NAME})
endfunction()

# ========== Google Test Drivers ==========
# All test drivers use Google Test infrastructure

if(BUILD_GTESTS AND GTEST_FOUND)
    message(STATUS "Configuring Google Test drivers...")
    
    # ========== Tests of the programs in samples/ ==========
    
    # SimpleGad - boolean gadgets test (GTest version)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/simplegad_gtest.cpp)
        add_gtest_driver_target(simplegad_gtest)
        add_gtest_driver_shard(simplegad_behavior_gtest simplegad_gtest
            FILTER "SimpleGadTest.*"
            TIMEOUT 180)
        add_gtest_driver_shard(simplegad_pixels_gtest simplegad_gtest
            FILTER "SimpleGadPixelTest.*"
            TIMEOUT 180)
    endif()
    
    # SimpleMenu - menu system test (Phase 107: persistent fixture, 2 shards for different configs)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/simplemenu_gtest.cpp)
        add_gtest_driver_target(simplemenu_gtest)
        add_gtest_driver_shard(simplemenu_behavior_gtest simplemenu_gtest
            FILTER "SimpleMenuTest.*"
            TIMEOUT 180)
        add_gtest_driver_shard(simplemenu_pixels_gtest simplemenu_gtest
            FILTER "SimpleMenuPixelTest.*"
            TIMEOUT 180)
    endif()
    
    # MenuLayout - advanced menu layout test (GTest version)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/menulayout_gtest.cpp)
        add_gtest_driver_target(menulayout_gtest)
        add_gtest_driver_shard(menulayout_behavior_gtest menulayout_gtest
            FILTER "MenuLayoutTest.*"
            TIMEOUT 180)
        add_gtest_driver_shard(menulayout_pixels_gtest menulayout_gtest
            FILTER "MenuLayoutPixelTest.*"
            TIMEOUT 180)
    endif()
    
    # CustomPointer - custom pointer test (GTest version)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/custompointer_gtest.cpp)
        add_gtest_driver(custompointer_gtest)
    endif()
    
    # The mouse pointers that lxa shows
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/pointer_gtest.cpp)
        add_gtest_driver(pointer_gtest)
    endif()

    # GadToolsMenu - GadTools menu test (GTest version)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/gadtoolsmenu_gtest.cpp)
        add_gtest_driver(gadtoolsmenu_gtest)
    endif()

    # GadTools API tests
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/gadtools_gtest.cpp)
        add_gtest_driver(gadtools_gtest)
        add_gtest_driver(testlook_gtest)
    endif()
    
    # FileReq - ASL file requester test (GTest version)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/filereq_gtest.cpp)
        add_gtest_driver(filereq_gtest)
    endif()
    
    # FontReq - ASL font requester test (GTest version)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/fontreq_gtest.cpp)
        add_gtest_driver_target(fontreq_gtest)
        add_gtest_driver_shard(fontreq_behavior_gtest fontreq_gtest
            FILTER "FontReqTest.RequesterOpens:FontReqTest.WindowPositionAndSize:FontReqTest.FontListDisplayed"
            TIMEOUT 180)
        add_gtest_driver_shard(fontreq_actions_gtest fontreq_gtest
            FILTER "FontReqTest.CancelButton:FontReqTest.OKButtonSelectsFont"
            TIMEOUT 180)
    endif()

    # ScreenModeReq - ASL screenmode requester test (GTest version)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/screenmodereq_gtest.cpp)
        add_gtest_driver(screenmodereq_gtest)
    endif()
    
    # ========== Input Tests ==========
    
    # InputEvents - mouse input
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/mousetest_gtest.cpp)
        add_gtest_driver(mousetest_gtest)
    endif()
    
    # Host window input: SDL events through display_poll_events() (Phase 281)
    if(SDL2_FOUND AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/hostinput_gtest.cpp)
        add_gtest_driver(hostinput_gtest)
        target_include_directories(hostinput_gtest PRIVATE ${SDL2_INCLUDE_DIRS})
    endif()

    # lxa --screen: the front screen in one host window (Phase 281)
    if(SDL2_FOUND AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/screenview_gtest.cpp)
        add_gtest_driver(screenview_gtest)
        target_include_directories(screenview_gtest PRIVATE ${SDL2_INCLUDE_DIRS})
    endif()

    # InputEvents - raw keyboard input
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/rawkey_gtest.cpp)
        add_gtest_driver(rawkey_gtest)
    endif()
    
    # SimpleGTGadget - GadTools gadget test (Phase 107: persistent fixture, 2 shards for different configs)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/simplegtgadget_gtest.cpp)
        add_gtest_driver_target(simplegtgadget_gtest)
        add_gtest_driver_shard(simplegtgadget_behavior_gtest simplegtgadget_gtest
            FILTER "SimpleGTGadgetTest.*"
            TIMEOUT 180)
        add_gtest_driver_shard(simplegtgadget_pixels_gtest simplegtgadget_gtest
            FILTER "SimpleGTGadgetPixelTest.*"
            TIMEOUT 180)
    endif()
    
    # UpdateStrGad - string gadget test
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/updatestrgad_gtest.cpp)
        add_gtest_driver(updatestrgad_gtest)
    endif()

    # Talk2Boopsi - BOOPSI gadget communication test (Phase 107b: persistent fixture, 2 shards for different configs)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/talk2boopsi_gtest.cpp)
        add_gtest_driver_target(talk2boopsi_gtest)
        add_gtest_driver_shard(talk2boopsi_behavior_gtest talk2boopsi_gtest
            FILTER "Talk2BoopsiTest.*"
            TIMEOUT 180)
        add_gtest_driver_shard(talk2boopsi_pixels_gtest talk2boopsi_gtest
            FILTER "Talk2BoopsiPixelTest.*"
            TIMEOUT 180)
    endif()

    # IntuiText - IntuiText rendering test
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/intuitext_gtest.cpp)
        add_gtest_driver(intuitext_gtest)
    endif()
    
    # TextUnderline - Text underline rendering test (Phase 157)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/text_underline_gtest.cpp)
        add_gtest_driver(text_underline_gtest)
    endif()

    # SetWindowTitles - title-bar repaint regression (Phase 158)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/setwindowtitles_gtest.cpp)
        add_gtest_driver(setwindowtitles_gtest)
    endif()
    
    # SimpleImage - Image rendering test
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/simpleimage_gtest.cpp)
        add_gtest_driver(simpleimage_gtest)
    endif()
    
    # EasyRequest - Easy requester test
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/easyrequest_gtest.cpp)
        add_gtest_driver(easyrequest_gtest)
        set_tests_properties(easyrequest_gtest PROPERTIES TIMEOUT 180)
    endif()

    # BackingStore - SMART_REFRESH backing store test (Phase 132)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/backingstore_gtest.cpp)
        add_gtest_driver(backingstore_gtest)
        set_tests_properties(backingstore_gtest PROPERTIES TIMEOUT 180)
    endif()

    # LayerBackFill - Phase 150 layer creation backfill regression
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/layer_backfill_gtest.cpp)
        add_gtest_driver(layer_backfill_gtest)
        set_tests_properties(layer_backfill_gtest PROPERTIES TIMEOUT 180)
    endif()

    # PropGadget chrome - Phase 152 PROPGADGET track-frame regression
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/propgadget_chrome_gtest.cpp)
        add_gtest_driver(propgadget_chrome_gtest)
        set_tests_properties(propgadget_chrome_gtest PROPERTIES TIMEOUT 180)
    endif()

    # Gadget disabled ghosting - Phase 156 regression
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/gadget_disabled_gtest.cpp)
        add_gtest_driver(gadget_disabled_gtest)
        set_tests_properties(gadget_disabled_gtest PROPERTIES TIMEOUT 180)
    endif()

    # GadToolsGadgets - GadTools gadget creation test (STRING_KIND, SLIDER_KIND, BUTTON_KIND)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/gadtoolsgadgets_gtest.cpp)
        add_gtest_driver_target(gadtoolsgadgets_gtest)
        add_gtest_driver_shard(gadtoolsgadgets_core_gtest gadtoolsgadgets_gtest
            FILTER "GadToolsGadgetsTest.AllGadgetsCreated:GadToolsGadgetsTest.WindowOpened:GadToolsGadgetsTest.RootlessWindowShowsContent:GadToolsGadgetsTest.GadgetsRefreshed:GadToolsGadgetsTest.EventLoopEntered:GadToolsGadgetsTest.CloseWindow"
            TIMEOUT 180)
        add_gtest_driver_shard(gadtoolsgadgets_pointer_gtest gadtoolsgadgets_gtest
            FILTER "GadToolsGadgetsTest.ButtonClick:GadToolsGadgetsTest.ButtonClickCompletesWithinOneVBlank:GadToolsGadgetsTest.SliderClick:GadToolsGadgetsTest.ButtonResetsSlider:GadToolsGadgetsTest.DepthGadgetClick:GadToolsGadgetsTest.ResizeDragKeepsWindowResponsive"
            TIMEOUT 180)
        add_gtest_driver_shard(gadtoolsgadgets_navigation_gtest gadtoolsgadgets_gtest
            FILTER "GadToolsGadgetsTest.SliderDrag:GadToolsGadgetsTest.TabCyclesStringGadgets"
            TIMEOUT 180)
        add_gtest_driver_shard(gadtoolsgadgets_keyboard_gtest gadtoolsgadgets_gtest
            FILTER "GadToolsGadgetsTest.ShiftTabCyclesBackward:GadToolsGadgetsTest.VanillaKeySliderIncrease:GadToolsGadgetsTest.VanillaKeySliderDecrease:GadToolsGadgetsTest.VanillaKeyActivateGadget"
            TIMEOUT 180)
        add_gtest_driver_shard(gadtoolsgadgets_pixels_a_gtest gadtoolsgadgets_gtest
            FILTER "GadToolsGadgetsPixelTest.WindowTitleBarRendered:GadToolsGadgetsPixelTest.ButtonBevelBorderRendered:GadToolsGadgetsPixelTest.StringGadgetBevelBorderRendered:GadToolsGadgetsPixelTest.StringGadgetDoubleBevelRendered"
            TIMEOUT 180)
        add_gtest_driver_shard(gadtoolsgadgets_pixels_b_gtest gadtoolsgadgets_gtest
            FILTER "GadToolsGadgetsPixelTest.StringGadgetTextRendered:GadToolsGadgetsPixelTest.ButtonLabelRendered:GadToolsGadgetsPixelTest.SliderKnobVisible:GadToolsGadgetsPixelTest.SliderBevelBorderRendered"
            TIMEOUT 180)
        add_gtest_driver_shard(gadtoolsgadgets_pixels_c_gtest gadtoolsgadgets_gtest
            FILTER "GadToolsGadgetsPixelTest.UnderscoreLabelRendered:GadToolsGadgetsPixelTest.SliderLevelValueRendered:GadToolsGadgetsPixelTest.SizeGadgetRendered:GadToolsGadgetsPixelTest.DepthGadgetRendered:GadToolsGadgetsPixelTest.ResizeKeepsSizeGadgetBordersClean"
            TIMEOUT 180)
    endif()
    
    # ========== API Tests ==========
    
    # API test - tests liblxa API functions
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/api_gtest.cpp)
        add_gtest_driver(api_gtest)
    endif()
    
    # Samples tests
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/samples_gtest.cpp)
        add_gtest_driver(samples_gtest)
    endif()

    # ========== Deep Dive App Tests ==========
    
    # Exec library tests
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/exec_gtest.cpp)
        add_gtest_driver(exec_gtest)
    endif()

    # DOS library tests
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/dos_gtest.cpp)
        add_gtest_driver(dos_gtest)
    endif()

    # Commands tests
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/commands_gtest.cpp)
        add_gtest_driver(commands_gtest)
    endif()

    # Graphics tests
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/graphics_gtest.cpp)
        add_gtest_driver(graphics_gtest)
    endif()

    # RTG screens on the host display (Phase 241)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/rtg_gtest.cpp)
        add_gtest_driver(rtg_gtest)
    endif()

    # RGBBoxes test
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/rgbboxes_gtest.cpp)
        add_gtest_driver(rgbboxes_gtest)
        set_tests_properties(rgbboxes_gtest PROPERTIES TIMEOUT 180)
    endif()

    # Intuition tests
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/intuition_gtest.cpp)
        add_gtest_driver_target(intuition_gtest)
        add_gtest_driver_shard(intuition_behavior_gtest intuition_gtest
            FILTER "IntuitionTest.*:Cases/CloseBusyTest.*:RequesterBasicDriverTest.*:DrawingHelpersDriverTest.*")
        add_gtest_driver_shard(intuition_menus_gtest intuition_gtest
            FILTER "MenuSessionTest.*:Seeds/MenuSessionTest.Stress/*:Seeds/MenuSessionTest.Screens/*")
        add_gtest_driver_shard(intuition_screens_gtest intuition_gtest
            FILTER "Seeds/MenuSessionTest.ScreensWithoutMenus/*:Seeds/MenuSessionTest.ScreensAndDrawing/*")
        add_gtest_driver_shard(intuition_drag_gtest intuition_gtest
            FILTER "DragTapTest.*:Seeds/DragTest.*")
    endif()
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/locks_gtest.cpp)
        add_gtest_driver(locks_gtest)
    endif()

    # Devices tests
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/devices_gtest.cpp)
        add_gtest_driver(devices_gtest)
    endif()

    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/determinism_gtest.cpp)
        add_gtest_driver(determinism_gtest)
    endif()

    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sound_gtest.cpp)
        add_gtest_driver(sound_gtest)
    endif()

    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/stub_telemetry_gtest.cpp)
        add_gtest_driver(stub_telemetry_gtest)
    endif()

    # Console tests
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/console_gtest.cpp)
        add_gtest_driver(console_gtest)
    endif()

    # Shell tests
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/shell_gtest.cpp)
        add_gtest_driver(shell_gtest)
    endif()

    # Misc tests
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/misc_gtest.cpp)
        add_gtest_driver(misc_gtest)
        set_tests_properties(misc_gtest PROPERTIES TIMEOUT 180)
    endif()

    # Misc Apps tests
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/apps_misc_gtest.cpp)
        add_gtest_driver(apps_misc_gtest)
    endif()

    # SysInfo - startup and interaction coverage
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sysinfo_gtest.cpp)
        add_gtest_driver(sysinfo_gtest)
    endif()

    # Layers tests
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/layers_gtest.cpp)
        add_gtest_driver(layers_gtest)
    endif()

    # ASM-One - assembler/editor test
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/asm_one_gtest.cpp)
        add_gtest_driver(asm_one_gtest)
    endif()
    
    # Devpac - HiSoft assembler test (Phase 107: persistent fixture, no sharding needed)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/devpac_gtest.cpp)
        add_gtest_driver(devpac_gtest)
    endif()

    # Devpac scrollbar / zoom gadget rendering tests (Phase 145)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/devpac_scrollbar_gtest.cpp)
        add_gtest_driver(devpac_scrollbar_gtest)
    endif()

    # Devpac Settings window tests (Phase 146)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/devpac_settings_gtest.cpp)
        add_gtest_driver(devpac_settings_gtest)
    endif()
    
    # KickPascal - Pascal IDE test
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/kickpascal_gtest.cpp)
        add_gtest_driver(kickpascal_gtest)
    endif()
    
    # MaxonBASIC - BASIC IDE test (Phase 107: persistent fixture, no sharding needed)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/maxonbasic_gtest.cpp)
        add_gtest_driver(maxonbasic_gtest)
    endif()
    
    # Cluster2 - Oberon-2 IDE test (Phase 107: persistent fixture, no sharding needed)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/cluster2_gtest.cpp)
        add_gtest_driver(cluster2_gtest)
    endif()

    # BlitzBasic2 - IDE startup and interaction test (Phase 107b: persistent fixture, single shard)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/blitzbasic2_gtest.cpp)
        add_gtest_driver(blitzbasic2_gtest)
    endif()

    # Vim 5.3 - startup and editing test
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/vim_gtest.cpp)
        add_gtest_driver_target(vim_gtest)
        add_gtest_driver_shard(vim_startup_gtest vim_gtest
            FILTER "VimTest.StartupOpensFileAndDrawsEditor:VimTest.ZStartupLatency"
            TIMEOUT 180)
        add_gtest_driver_shard(vim_editing_gtest vim_gtest
            FILTER "VimTest.CursorAndInsertModeRedrawWindow:VimTest.InsertModeTypingAndCommandModeWriteFile:VimTest.TypingAndSavingWritesHostFile"
            TIMEOUT 180)
    endif()

    # FinalWriter_D - word processor startup and interaction test.
    # Sharded into two groups (each ~90s); a single binary cannot fit all
    # 8 enabled tests under the 180s default timeout because each test
    # requires a full FinalWriter_D startup (~19s).  IMPORTANT: when
    # adding a new test, update the appropriate FILTER below or it will
    # be silently orphaned (PPaint Phase 121 / FW Phase 124 lesson).
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/finalwriter_gtest.cpp)
        add_gtest_driver_target(finalwriter_gtest)
        add_gtest_driver_shard(finalwriter_startup_gtest finalwriter_gtest
            FILTER "FinalWriterTest.StartupOpensVisibleWindow:FinalWriterTest.MainWindowCaptureShowsEditorRegions:FinalWriterTest.ZStartupDialogTitleIsFinalWriterVersion:FinalWriterTest.ZStartupDialogExposesExpectedGadgetCount:FinalWriterTest.ZStartupLatency"
            TIMEOUT 180)
        add_gtest_driver_shard(finalwriter_dialog_gtest finalwriter_gtest
            FILTER "FinalWriterTest.ZBottomButtonsResolveToValidGadgets:FinalWriterTest.ZDisplayOptionsListIsLocatable:FinalWriterTest.ZNoMissingLibraryOrPanicAtStartup:FinalWriterTest.ZStartupDialogContentSurvivesIdle"
            TIMEOUT 180)
        # Phase 243: the editor on the 800x600 RTG Workbench (rtg profile)
        add_gtest_driver_shard(finalwriter_rtg_gtest finalwriter_gtest
            FILTER "FinalWriterRtgTest.AcceptDialogOpensEditorWindow"
            TIMEOUT 180)
    endif()

    # PPaint - paint package startup, probe-window geometry, and canvas tests.
    # Unsharded: per-test fixture restart keeps each case under the timeout, and
    # a hardcoded filter previously caused new Z-tests to be silently skipped.
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/ppaint_gtest.cpp)
        add_gtest_driver(ppaint_gtest)
    endif()

    # SIGMAth2 - startup, visual smoke, and interaction coverage
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/sigma_gtest.cpp)
        add_gtest_driver_target(sigma_gtest)
        add_gtest_driver_shard(sigma_startup_gtest sigma_gtest
            FILTER "SIGMAth2Test.StartupOpensVisibleAnalysisWindow:SIGMAth2Test.StartupKeepsRunningWithoutResourceFailures:SIGMAth2Test.MainWindowCaptureContainsVisibleUiRegions:SIGMAth2Test.MenuBarRightMouseSmokeKeepsAnalysisWindowAlive:SIGMAth2Test.ZStartupLatency"
            TIMEOUT 180)
        add_gtest_driver_shard(sigma_interaction_gtest sigma_gtest
            FILTER "SIGMAth2Test.AnalysisWindowGadgetGridLayout:SIGMAth2Test.AboutDialogOpensAndCloses:SIGMAth2Test.ButtonClickInteraction:SIGMAth2Test.StringGadgetAcceptsInput:SIGMAth2Test.ScrollGadgetInteraction:SIGMAth2Test.ButtonAreaGadgetsAreConsistentlyPlaced:SIGMAth2Test.DisplayFrameContainsRenderedContent:SIGMAth2Test.FileMenuOpenSurvivesRequester"
            TIMEOUT 180)
    endif()

    # DPaint V - Graphics editor test
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/dpaint_gtest.cpp)
        add_gtest_driver(dpaint_gtest)
    endif()

    # Directory Opus 4 - file manager startup and interaction test (Phase 121)
     if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/dopus_gtest.cpp)
         add_gtest_driver(dopus_gtest)
     endif()

     if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/typeface_gtest.cpp)
         add_gtest_driver(typeface_gtest)
     endif()

    # DataTypes library tests (Phase 143)
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/datatypes_gtest.cpp)
        add_gtest_driver(datatypes_gtest)
    endif()

    # Startup smoke tests (Phase 144) — parameterised per-app startup check
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/smoke_gtest.cpp)
        add_gtest_driver(smoke_gtest)
        set_tests_properties(smoke_gtest PROPERTIES TIMEOUT 300)
    endif()

    message(STATUS "Google Test drivers configured")

    # Is every test in exactly one test of ctest?  Run with: ctest -R shard_coverage_check
    if(Python3_FOUND)
        add_test(
            NAME shard_coverage_check
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/check_shard_coverage.py
                --build ${CMAKE_BINARY_DIR}
        )
        set_tests_properties(shard_coverage_check PROPERTIES
            TIMEOUT 60
            LABELS "meta"
        )

        # Phase 203: doc/stub-inventory.md must list every LXA_UNIMPLEMENTED
        # site; regenerate with tools/stub_inventory.py.
        add_test(
            NAME stub_inventory_check
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_SOURCE_DIR}/tools/stub_inventory.py --check
                --build ${CMAKE_BINARY_DIR}
        )
        set_tests_properties(stub_inventory_check PROPERTIES
            TIMEOUT 60
            LABELS "meta"
        )

        # Phase 281: room for the next ROM changes (at least 16 KB)
        add_test(
            NAME rom_room_check
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_SOURCE_DIR}/tools/rom_room.py
                ${CMAKE_BINARY_DIR}/target/rom/lxa.rom.bin --min 16384
        )
        set_tests_properties(rom_room_check PROPERTIES
            TIMEOUT 60
            LABELS "meta"
        )

        # Phase 294: the ROM and the programs are the same wherever lxa is built
        add_test(
            NAME build_path_check
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_SOURCE_DIR}/tools/build_path.py --path=${CMAKE_SOURCE_DIR}
                ${CMAKE_BINARY_DIR}/target/rom/lxa.rom
                ${CMAKE_BINARY_DIR}/target/sys
        )
        set_tests_properties(build_path_check PROPERTIES
            TIMEOUT 60
            LABELS "meta"
        )

        # Phase 258: no data pointer in the stack pointer
        add_test(
            NAME sp_check
            COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_SOURCE_DIR}/tools/sp_check.py
                ${CMAKE_BINARY_DIR}/target/sys/Libs
                ${CMAKE_BINARY_DIR}/target/sys/Devs
                ${CMAKE_BINARY_DIR}/target/rom/lxa.rom.hunk
        )
        set_tests_properties(sp_check PROPERTIES
            TIMEOUT 60
            LABELS "meta"
        )

        # Task F2: nothing of the compiler's libamiga.a in any Amiga program
        if(M68K_GCC)
            add_test(
                NAME alib_check
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/alib_check.py ${CMAKE_BINARY_DIR}
            )
            set_tests_properties(alib_check PROPERTIES
                TIMEOUT 60
                LABELS "meta"
            )
        endif()

        # The Python tests of tests/<DIR>: NAMES as in tests/pyshard.py, which runs them.
        # shard_coverage_check fails when a test is in none of these, or in two.
        function(add_python_test NAME DIR TIMEOUT)
            add_test(
                NAME ${NAME}
                COMMAND ${session} ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/pyshard.py ${ARGN}
                WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/tests/${DIR}
            )
            set_tests_properties(${NAME} PROPERTIES
                TIMEOUT ${TIMEOUT}
                ENVIRONMENT "LXA_BUILD=${CMAKE_BINARY_DIR}"
            )
            if(DIR STREQUAL "rdd")
                set_tests_properties(${NAME} PROPERTIES LABELS "rdd")
            endif()
        endfunction()

        # Phase 212: Python RDD tooling (pylxa bindings, snapshot bundles)
        add_python_test(rdd_python rdd 300 --but test_artwork --but test_alib --but test_long_run
            --but test_starter_scenarios --but test_savelook --but test_disklibs)
        # the longest tests of that directory, apart
        add_python_test(rdd_artwork rdd 300 test_artwork)
        add_python_test(rdd_long_run rdd 300 test_alib test_long_run)
        foreach(backend lxa ref)
            add_python_test(rdd_starter_${backend} rdd 300 -v       # names what is skipped
                test_starter_scenarios.StarterScenarios.test_${backend}_backend)
        endforeach()
        foreach(system Lxa TheReference)
            string(TOLOWER ${system} name)
            add_python_test(rdd_savelook_${name} rdd 300 -v test_savelook.On${system})
        endforeach()

        # Task O2: lxa's disk libraries outside of lxa
        add_python_test(rdd_disklibs_lxa rdd 300 -v
            test_disklibs.HostCalls test_disklibs.Judging test_disklibs.OnLxa test_disklibs.MultiView)
        add_python_test(rdd_disklibs_thereference rdd 300 -v test_disklibs.OnTheReference)

        # Phase 276: lxa on the command line (stdout, stderr, exit code)
        foreach(part RANGE 1 5)
            add_python_test(cli_python_${part} cli 180 --shard ${part}/5 test_cli)
        endforeach()
        add_python_test(cli_clipboard_x11 cli 180 test_clipboard.ClipboardTest)
        add_python_test(cli_clipboard_wayland cli 180 test_clipboard.WaylandTest)
        add_python_test(cli_clipboard_xwayland cli 180 test_clipboard.XwaylandTest)
        foreach(name hostenv install keyboard look pointer release)        # release: tools/release.sh
            add_python_test(cli_${name} cli 180 test_${name})
        endforeach()
        add_python_test(cli_present cli 180 test_present --but test_present.SlowServerTest)
        # its longest tests, apart.  The limit is more than their own together, which only a
        # very busy machine needs; -v names what is skipped.
        add_python_test(cli_present_slow cli 240 -v test_present.SlowServerTest)

        # Phase 230: every app in ../lxa-apps (LXA_APPS) has a valid manifest
        # apps/<App>.json whose executable and assigns exist.  Skipped (77)
        # when the corpus is not installed; the schema is checked regardless.
        add_test(
            NAME corpus_check
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/rdd/corpus.py --check
        )
        set_tests_properties(corpus_check PROPERTIES
            TIMEOUT 60
            LABELS "rdd"
            SKIP_RETURN_CODE 77
        )

        # What is not here is compared less, or not at all: say so where a new
        # clone is configured, not only in the tests' results.
        execute_process(
            COMMAND ${Python3_EXECUTABLE} -m rdd.captures
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/tools
            OUTPUT_VARIABLE _captures_missing
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        if(_captures_missing)
            message(STATUS "${_captures_missing}")
        endif()

        # Phase 215: reference goldens (tests/golden/<app>/<scenario>), one
        # test per golden.  Picked up at configure time; a golden is
        # quarantined via "disabled": {"phase": N} in its golden.json.  One
        # whose captures are kept outside of the repository and are not there
        # (rdd/captures.py, LXA_PRIVATE_GOLDENS) is skipped; one without its
        # pictures or the original look is compared without the pictures.
        file(GLOB _golden_jsons CONFIGURE_DEPENDS
            ${CMAKE_SOURCE_DIR}/tests/golden/*/*/golden.json)
        foreach(_gj ${_golden_jsons})
            get_filename_component(_gdir ${_gj} DIRECTORY)
            get_filename_component(_gscn ${_gdir} NAME)
            get_filename_component(_gapp_dir ${_gdir} DIRECTORY)
            get_filename_component(_gapp ${_gapp_dir} NAME)
            file(READ ${_gj} _gjson)
            string(JSON _gdisabled ERROR_VARIABLE _gerr GET ${_gjson} disabled)
            add_test(
                NAME golden_${_gapp}_${_gscn}
                COMMAND ${session} ${Python3_EXECUTABLE} -m rdd golden ${_gdir}
                    --build ${CMAKE_BINARY_DIR}
                WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/tools
            )
            set_tests_properties(golden_${_gapp}_${_gscn} PROPERTIES
                TIMEOUT 180
                LABELS "golden"
                SKIP_RETURN_CODE 77
            )
            if(NOT _gerr AND NOT _gdisabled STREQUAL "null" AND NOT _gdisabled STREQUAL "")
                set_tests_properties(golden_${_gapp}_${_gscn} PROPERTIES DISABLED TRUE)
            endif()
        endforeach()
        add_test(
            NAME golden_lint
            COMMAND ${Python3_EXECUTABLE} -m rdd golden --lint
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/tools
        )
        set_tests_properties(golden_lint PROPERTIES TIMEOUT 60 LABELS "golden;meta"
            ENVIRONMENT "LXA_BUILD=${CMAKE_BINARY_DIR}")

        # Phase 294: pictures of lxa's own look, one test per scenario
        # (tests/pictures/README.md).
        file(GLOB _picture_dirs CONFIGURE_DEPENDS LIST_DIRECTORIES true ${CMAKE_SOURCE_DIR}/tests/pictures/*)
        foreach(_dir ${_picture_dirs})
            if(IS_DIRECTORY ${_dir})
                get_filename_component(_name ${_dir} NAME)
                add_test(
                    NAME pictures_${_name}
                    COMMAND ${session} ${Python3_EXECUTABLE} -m rdd pictures ${_name} --build ${CMAKE_BINARY_DIR}
                    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/tools
                )
                set_tests_properties(pictures_${_name} PROPERTIES
                    TIMEOUT 180 LABELS "pictures" SKIP_RETURN_CODE 77 ENVIRONMENT "LXA_BUILD=${CMAKE_BINARY_DIR}")
            endif()
        endforeach()
        add_test(
            NAME pictures_lint
            COMMAND ${Python3_EXECUTABLE} -m rdd pictures --lint
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/tools
        )
        set_tests_properties(pictures_lint PROPERTIES TIMEOUT 60 LABELS "pictures;meta")

        # Phase 294: nothing here or in an installation has the fonts and images
        # of AmigaOS 3.1; skipped without the originals to compare with.
        add_test(
            NAME own_look_check
            COMMAND ${Python3_EXECUTABLE} -m rdd.artwork --build ${CMAKE_BINARY_DIR}
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/tools
        )
        set_tests_properties(own_look_check PROPERTIES
            TIMEOUT 300 PROCESSORS 8 LABELS "rdd;meta" SKIP_RETURN_CODE 77)

        # Phase 220: lxa output of every test program equals the output
        # captured on real AmigaOS 3.1 (tests/**/expected.ref.out).
        foreach(_shard 0 1 2 3)
            add_test(
                NAME ref_expected_outputs_${_shard}
                COMMAND ${session} ${Python3_EXECUTABLE} -m rdd suite-ref --lxa-check --timeout 60000
                    --shard ${_shard}/4 -j 4 --build ${CMAKE_BINARY_DIR}
                WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/tools
            )
            set_tests_properties(ref_expected_outputs_${_shard} PROPERTIES
                TIMEOUT 300 LABELS "rdd;golden")
        endforeach()
        # A program whose output shows what glyphs or images look like prints
        # something else with another look.  Only one with "rdd: original look" in
        # its source may do so: its expected output is kept outside of the repository.
        add_test(
            NAME ref_outputs_other_look
            COMMAND ${session} ${Python3_EXECUTABLE} -m rdd suite-ref --lxa-check --pixels --timeout 60000
                -j 4 --build ${CMAKE_BINARY_DIR}
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/tools
        )
        set_tests_properties(ref_outputs_other_look PROPERTIES
            TIMEOUT 300 LABELS "rdd;golden" ENVIRONMENT "LXA_TEST_LOOK=tests/look/other.look")
        add_test(
            NAME ref_suite_lint
            COMMAND ${Python3_EXECUTABLE} -m rdd suite-ref --lint --build ${CMAKE_BINARY_DIR}
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/tools
        )
        set_tests_properties(ref_suite_lint PROPERTIES TIMEOUT 60 LABELS "rdd;meta")

        # Phase 211: the RDD reference machine (real AmigaOS 3.1 under
        # FS-UAE) with the lxaprobe agent.  Skipped (exit 77) when the
        # user's AmigaOS media or FS-UAE are not installed.
        add_test(
            NAME refsys_selftest
            COMMAND ${session} ${Python3_EXECUTABLE}
                ${CMAKE_SOURCE_DIR}/tools/refsys/selftest.py --id 9
        )
        set_tests_properties(refsys_selftest PROPERTIES
            TIMEOUT 120
            LABELS "refsys"
            SKIP_RETURN_CODE 77
        )
    else()
        message(WARNING "Python3 not found; shard_coverage_check test will not be registered")
     endif()
endif()
