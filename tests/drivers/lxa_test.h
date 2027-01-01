/**
 * lxa_test.h - Base class and utilities for lxa Google Test suites
 *
 * Provides common functionality for all lxa tests including:
 * - Automatic liblxa initialization and cleanup
 * - Common test fixtures and helpers
 * - Standard assertions and matchers
 */

#ifndef LXA_TEST_H
#define LXA_TEST_H

#include <gtest/gtest.h>
#include "lxa_api.h"
extern "C" {
#include "look.h"
}
#include <png.h>
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <regex>
#include <sstream>
#include <string>
#include <chrono>
#include <cstring>
#include <limits.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/stat.h>
#include <cstdio>
#include <cstdlib>
#include <vector>

/* LXA_TEST_PREFIX and LXA_SCREENSHOTS_DIR come from CMakeLists.txt */

namespace lxa {
namespace testing {

/**
 * Save a screenshot to screenshots/lxa-tests/<name>.png.
 * Creates the directory if it does not exist.
 * Always overwrites any existing file with the same name so the folder
 * always reflects the most recent test run.
 *
 * Uses lxa_capture_screen() which flushes the display before saving.
 * Returns true on success.
 */
inline bool SaveScreenshot(const std::string& name)
{
    std::string dir = LXA_SCREENSHOTS_DIR;
    std::string cmd = "mkdir -p " + dir;
    system(cmd.c_str());
    std::string path = dir + "/" + name + ".png";
    return lxa_capture_screen(path.c_str());
}

struct RgbImage {
    int width;
    int height;
    std::vector<uint8_t> pixels;
};

inline RgbImage LoadPng(const std::string& path) {
    std::ifstream capture(path, std::ios::binary);
    RgbImage image = {0, 0, {}};
    png_byte header[8];

    EXPECT_TRUE(capture.good()) << "Failed to open captured PNG image at " << path;
    if (!capture.good()) {
        return image;
    }

    capture.read(reinterpret_cast<char*>(header), sizeof(header));
    EXPECT_EQ(capture.gcount(), static_cast<std::streamsize>(sizeof(header)));
    if (capture.gcount() != static_cast<std::streamsize>(sizeof(header))) {
        return image;
    }
    EXPECT_EQ(png_sig_cmp(header, 0, sizeof(header)), 0)
        << "Captured image should use the PNG format";
    if (png_sig_cmp(header, 0, sizeof(header)) != 0) {
        return image;
    }

    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    EXPECT_NE(png, nullptr);
    if (png == nullptr) {
        return image;
    }
    png_infop info = png_create_info_struct(png);
    EXPECT_NE(info, nullptr);
    if (info == nullptr) {
        png_destroy_read_struct(&png, nullptr, nullptr);
        return image;
    }

    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, nullptr);
        ADD_FAILURE() << "Failed to decode PNG image at " << path;
        return image;
    }

    png_set_read_fn(
        png,
        &capture,
        [](png_structp png_ptr, png_bytep data, png_size_t length) {
            std::istream* stream = static_cast<std::istream*>(png_get_io_ptr(png_ptr));
            stream->read(reinterpret_cast<char*>(data), static_cast<std::streamsize>(length));
            if (stream->gcount() != static_cast<std::streamsize>(length)) {
                png_error(png_ptr, "Unexpected end of PNG stream");
            }
        });
    png_set_sig_bytes(png, sizeof(header));
    png_read_info(png, info);

    if (png_get_bit_depth(png, info) == 16) {
        png_set_strip_16(png);
    }
    if (png_get_color_type(png, info) == PNG_COLOR_TYPE_PALETTE) {
        png_set_palette_to_rgb(png);
    }
    if (png_get_color_type(png, info) == PNG_COLOR_TYPE_GRAY &&
        png_get_bit_depth(png, info) < 8) {
        png_set_expand_gray_1_2_4_to_8(png);
    }
    if (png_get_valid(png, info, PNG_INFO_tRNS)) {
        png_set_tRNS_to_alpha(png);
    }
    if (png_get_color_type(png, info) == PNG_COLOR_TYPE_GRAY ||
        png_get_color_type(png, info) == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png);
    }
    if (png_get_color_type(png, info) & PNG_COLOR_MASK_ALPHA) {
        png_set_strip_alpha(png);
    }

    png_read_update_info(png, info);

    image.width = static_cast<int>(png_get_image_width(png, info));
    image.height = static_cast<int>(png_get_image_height(png, info));
    EXPECT_GT(image.width, 0);
    EXPECT_GT(image.height, 0);
    if (image.width <= 0 || image.height <= 0) {
        png_destroy_read_struct(&png, &info, nullptr);
        return image;
    }

    png_size_t rowbytes = png_get_rowbytes(png, info);
    EXPECT_EQ(rowbytes, static_cast<png_size_t>(image.width) * 3u)
        << "Captured PNG should decode to RGB rows";
    if (rowbytes != static_cast<png_size_t>(image.width) * 3u) {
        png_destroy_read_struct(&png, &info, nullptr);
        image = {0, 0, {}};
        return image;
    }

    image.pixels.resize(static_cast<size_t>(image.height) * static_cast<size_t>(rowbytes));
    std::vector<png_bytep> rows(static_cast<size_t>(image.height));
    for (int y = 0; y < image.height; ++y) {
        rows[static_cast<size_t>(y)] = image.pixels.data() + static_cast<size_t>(y) * rowbytes;
    }

    png_read_image(png, rows.data());
    png_read_end(png, nullptr);
    png_destroy_read_struct(&png, &info, nullptr);

    return image;
}

/**
 * Helper function to find ROM path.
 */
inline const char* FindRomPath() {
    static std::string rom_path;
    const char* locations[] = {
        "target/rom/lxa.rom",
        "../target/rom/lxa.rom",
        "../../target/rom/lxa.rom",
        "build/target/rom/lxa.rom",
        nullptr
    };
    
    for (int i = 0; locations[i]; i++) {
        if (access(locations[i], R_OK) == 0) {
            rom_path = locations[i];
            return rom_path.c_str();
        }
    }
    
    // Debug: print current directory to help diagnose
    char cwd[1024];
    if (getcwd(cwd, sizeof(cwd)) != nullptr) {
        fprintf(stderr, "Warning: Could not find ROM, current dir: %s\n", cwd);
    }
    
    return nullptr;
}

/**
 * Why lxa cannot use a look file, or an empty text.  A test may take a failing
 * lxa_init() for a reason to skip, and lxa goes on with its own look, so this is
 * asked before any test starts.
 */
inline std::string LookProblem(const std::string& look) {
    const char* path = FindRomPath();
    std::ifstream file(path ? path : "", std::ios::binary);
    std::vector<char> rom((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    char reason[256];

    return look_install(reinterpret_cast<uint8_t*>(rom.data()), rom.size(), look.c_str(), reason, sizeof(reason)) ? "" : reason;
}

/**
 * The look of every lxa that a driver starts: lxa's own, or the look file
 * LXA_TEST_LOOK, which stands in for it (a relative path counts from the
 * repository).  It is chosen before main(), so the user's LXA_LOOK never counts,
 * whatever way a driver calls lxa_init(), and a file that lxa cannot use ends the
 * driver.  The same rule as in own_look() of tools/rdd/pylxa.py.
 */
inline const bool g_look_chosen = [] {
    const char* name = getenv("LXA_TEST_LOOK");
    std::string look = name && *name ? name : "own", problem;

    if (look != "own") {
        if (look[0] != '/')
            look = std::string(LXA_SOURCE_DIR) + "/" + look;
        if (access(look.c_str(), F_OK) != 0) {
            fprintf(stderr, "LXA_TEST_LOOK: there is no look file %s\n", look.c_str());
            exit(2);
        }
        problem = LookProblem(look);
        if (!problem.empty()) {
            fprintf(stderr, "LXA_TEST_LOOK: the look %s cannot be used: %s\n", look.c_str(), problem.c_str());
            exit(2);
        }
    }
    setenv("LXA_LOOK", look.c_str(), 1);
    return true;
}();

/**
 * Helper function to find samples path.
 */
inline const char* FindSamplesPath() {
    static std::string samples_path;
    const char* locations[] = {
        "target/samples/Samples",
        "../target/samples/Samples",
        "../../target/samples/Samples",
        "build/target/samples/Samples",
        nullptr
    };
    
    for (int i = 0; locations[i]; i++) {
        if (access(locations[i], F_OK) == 0) {
            samples_path = locations[i];
            return samples_path.c_str();
        }
    }
    
    return nullptr;
}

/**
 * Helper function to find system commands path.
 */
inline const char* FindCommandsPath() {
    static std::string commands_path;
    const char* locations[] = {
        "target/sys/C",
        "../target/sys/C",
        "../../target/sys/C",
        "build/target/sys/C",
        nullptr
    };
    
    for (int i = 0; locations[i]; i++) {
        if (access(locations[i], F_OK) == 0) {
            commands_path = locations[i];
            return commands_path.c_str();
        }
    }
    
    return nullptr;
}

/**
 * Helper function to find system commands path (System/Shell).
 */
inline const char* FindSystemPath() {
    static std::string system_path;
    const char* locations[] = {
        "target/sys/System",
        "../target/sys/System",
        "../../target/sys/System",
        "build/target/sys/System",
        nullptr
    };
    
    for (int i = 0; locations[i]; i++) {
        if (access(locations[i], F_OK) == 0) {
            system_path = locations[i];
            return system_path.c_str();
        }
    }
    
    return nullptr;
}

/**
 * Helper function to find system base path (containing System/ directory).
 */
inline const char* FindSystemBasePath() {
    static std::string system_base_path;
    const char* locations[] = {
        "target/sys",
        "../target/sys",
        "../../target/sys",
        "build/target/sys",
        nullptr
    };
    
    for (int i = 0; locations[i]; i++) {
        std::string check_path = std::string(locations[i]) + "/System";
        if (access(check_path.c_str(), F_OK) == 0) {
            system_base_path = locations[i];
            return system_base_path.c_str();
        }
    }
    
    return nullptr;
}

/**
 * Helper function to find system libraries path (Libs/).
 */
inline const char* FindSystemLibsPath() {
    static std::string system_libs_path;
    const char* base = FindSystemBasePath();
    if (base == nullptr) {
        return nullptr;
    }

    system_libs_path = std::string(base) + "/Libs";
    if (access(system_libs_path.c_str(), F_OK) == 0) {
        return system_libs_path.c_str();
    }

    return nullptr;
}

/**
 * Helper function to find lxa's own devices (Devs/).
 */
inline const char* FindSystemDevsPath() {
    static std::string system_devs_path;
    const char* base = FindSystemBasePath();
    if (base == nullptr) {
        return nullptr;
    }

    system_devs_path = std::string(base) + "/Devs";
    return access(system_devs_path.c_str(), F_OK) == 0 ? system_devs_path.c_str() : nullptr;
}

/**
 * Helper function to find the gadgets path (Libs/gadgets/): lxa's own gadget
 * classes in the build tree, for the GADGETS: assign.  An application's classes
 * are in its own drawer.
 */
inline const char* FindGadgetsPath() {
    static std::string gadgets_path;
    const char* base = FindSystemLibsPath();
    if (base == nullptr) {
        return nullptr;
    }

    gadgets_path = std::string(base) + "/gadgets";
    return access(gadgets_path.c_str(), F_OK) == 0 ? gadgets_path.c_str() : nullptr;
}

/**
 * Helper function to find lxa-apps directory.
 */
inline const char* FindAppsPath() {
    static std::string apps_path;
    char resolved[PATH_MAX];
    /* LXA_APPS overrides the search (git worktrees live elsewhere) */
    const char* env = getenv("LXA_APPS");
    if (env && *env && access(env, F_OK) == 0) {
        apps_path = realpath(env, resolved) ? resolved : env;
        return apps_path.c_str();
    }
    const char* locations[] = {
        "../lxa-apps",
        "../../lxa-apps",
        "../../../lxa-apps",
        "lxa-apps",
        "../src/lxa-apps",
        "../../src/lxa-apps",
        nullptr
    };
    
    for (int i = 0; locations[i]; i++) {
        if (access(locations[i], F_OK) == 0) {
            if (realpath(locations[i], resolved) != nullptr) {
                apps_path = resolved;
            } else {
                apps_path = locations[i];
            }
            return apps_path.c_str();
        }
    }
    
    return nullptr;
}

/**
 * The assigns every test needs: SYS:, LIBS:, DEVS:, APPS: and C:.  Call it after
 * lxa_init(); a directory that is not there is left out.
 */
inline void AddSystemAssigns() {
    if (const char* samples = FindSamplesPath()) lxa_add_assign("SYS", samples);
    if (const char* base = FindSystemBasePath()) lxa_add_assign_path("SYS", base);
    if (const char* libs = FindSystemLibsPath()) lxa_add_assign("LIBS", libs);
    if (const char* devs = FindSystemDevsPath()) lxa_add_assign_path("DEVS", devs);
    if (const char* apps = FindAppsPath()) lxa_add_assign("APPS", apps);
    if (const char* commands = FindCommandsPath()) lxa_add_assign("C", commands);
}

/**
 * The lines in which a test program reports an error: FAIL, ERROR or WARN(ING) as a word of
 * its own in capitals.  "PASS: no such file gives ERROR_OBJECT_NOT_FOUND" is none.
 */
inline std::string ReportedErrors(const std::string& output) {
    static const std::regex error("(^|[^A-Za-z0-9_])(FAIL[A-Z]*|ERRORS?|WARN|WARNING)([^A-Za-z0-9_]|$)");
    std::istringstream lines(output);
    std::string line, errors;

    while (std::getline(lines, line))
        if (std::regex_search(line, error))
            errors += line + "\n";
    return errors;
}

/**
 * The verdict on a program that checks itself: it ended in time and returned 0 (`result` is
 * what lxa_run_until_exit() returned, -1 after the time limit), nothing crashed meanwhile, it
 * reports no error, and `passed` is in the last line of its output and nowhere before. So
 * the text says that the program got to its end: one that prints PASS after each step needs
 * another text than "PASS", which would be there after the first step, too.
 */
inline void ExpectPassed(const std::string& program, int result, const std::string& output,
                         const std::string& passed = "PASS") {
    EXPECT_NE(result, -1) << program << " did not end within the time limit\n" << output;
    EXPECT_TRUE(result == 0 || result == -1) << program << " returned " << result << "\n" << output;
    EXPECT_EQ(ReportedErrors(output), "") << program << " reports errors\n" << output;
    EXPECT_EQ(lxa_get_exception_log(nullptr, 0), 0) << program << ": CPU exceptions\n" << output;

    size_t end = output.find_last_not_of(" \r\n"), at = output.find(passed);
    size_t last_line = end == std::string::npos ? 0 : output.rfind('\n', end) + 1;     /* npos + 1 is 0 */
    EXPECT_TRUE(at != std::string::npos && at >= last_line)
        << program << " does not say \"" << passed << "\" in its last line, and only there\n" << output;
}

struct ScreenArea { int x1, y1, x2, y2; };

/**
 * The drop-down of a menu on the screen: all its items, with the menu's edge and
 * a few pixels around it, but not the title bar above.
 */
inline bool DropDownArea(int window_index, int menu, ScreenArea* area) {
    int x, y, w, h;
    bool found = false;

    *area = {INT_MAX, INT_MAX, 0, 0};
    for (int item = 0; lxa_get_menu_rect(window_index, menu, item, -1, &x, &y, &w, &h); item++) {
        area->x1 = std::min(area->x1, x);
        area->y1 = std::min(area->y1, y);
        area->x2 = std::max(area->x2, x + w - 1);
        area->y2 = std::max(area->y2, y + h - 1);
        found = true;
    }
    area->x1 = std::max(0, area->x1 - 8);
    area->x2 += 8;
    area->y2 += 8;
    return found;
}

/** The pens in an area of the screen, row by row. */
inline std::vector<int> ReadPens(const ScreenArea& area) {
    std::vector<int> pens;

    lxa_flush_display();
    for (int y = area.y1; y <= area.y2; y++)
        for (int x = area.x1; x <= area.x2; x++) {
            int pen = -1;
            lxa_read_pixel(x, y, &pen);
            pens.push_back(pen);
        }
    return pens;
}

/** How many pixels differ; -1 if the areas do. */
inline int CountDifferent(const std::vector<int>& a, const std::vector<int>& b) {
    int n = 0;

    for (size_t i = 0; i < a.size() && i < b.size(); i++)
        n += a[i] != b[i];
    return a.size() == b.size() ? n : -1;
}

/**
 * Opens a menu with the right button, picks its first item and looks at every pixel of
 * the drop-down and around it: it has to be there while the menu is open, and what was
 * under it afterwards.
 */
inline void CheckDropDownRestored(int window_index, int menu) {
    ScreenArea area;
    int tx, ty, tw, th, ix, iy, iw, ih;

    ASSERT_TRUE(DropDownArea(window_index, menu, &area));
    ASSERT_TRUE(lxa_get_menu_rect(window_index, menu, -1, -1, &tx, &ty, &tw, &th));
    ASSERT_TRUE(lxa_get_menu_rect(window_index, menu, 0, -1, &ix, &iy, &iw, &ih));

    const std::vector<int> before = ReadPens(area);
    ASSERT_GT(std::count_if(before.begin(), before.end(), [](int pen) { return pen > 0; }), 0)
        << "the window should lie under the menu";

    ASSERT_TRUE(lxa_inject_drag_begin(tx + tw / 2, ty + th / 2, LXA_MOUSE_RIGHT));
    EXPECT_GT(CountDifferent(before, ReadPens(area)), iw * ih) << "the menu is open";
    ASSERT_TRUE(lxa_inject_drag_step(ix + iw / 2, iy + ih / 2));
    ASSERT_TRUE(lxa_inject_drag_end(ix + iw / 2, iy + ih / 2));
    EXPECT_EQ(CountDifferent(before, ReadPens(area)), 0)
        << "pixels of " << before.size() << " are left of the menu at " << area.x1 << "," << area.y1
        << " to " << area.x2 << "," << area.y2;
}

/**
 * Phase 201: deadline for test wait loops.
 *
 * Measured in *emulated* time on the deterministic clock, so a wait that
 * passes on an idle machine passes on a loaded one too.  A wall-clock guard
 * (10x the timeout, at least 60 s) catches genuine hangs.  Once the program
 * has exited emulated time no longer advances, so the deadline expires.
 */
class EmuDeadline {
public:
    explicit EmuDeadline(int timeout_ms)
        : start_us_(lxa_get_time_us()),
          timeout_us_((uint64_t)(timeout_ms > 0 ? timeout_ms : 0) * 1000ull),
          wall_start_(std::chrono::steady_clock::now()),
          guard_ms_(timeout_ms * 10L > 60000L ? timeout_ms * 10L : 60000L) {}

    bool Expired() const {
        if (lxa_get_time_us() - start_us_ >= timeout_us_)
            return true;
        /* Emulated time stops when the program has exited: allow one more
         * pass of the caller's loop (so it can check its condition against
         * the final state), then expire. */
        if (!lxa_is_running()) {
            if (!stopped_seen_) {
                stopped_seen_ = true;
                return false;
            }
            return true;
        }
        auto wall = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - wall_start_).count();
        return wall >= guard_ms_;
    }

private:
    uint64_t start_us_;
    uint64_t timeout_us_;
    std::chrono::steady_clock::time_point wall_start_;
    long guard_ms_;
    mutable bool stopped_seen_ = false;
};

/**
 * Base test fixture for all lxa tests.
 * Provides automatic setup/teardown of the lxa emulator.
 */
class LxaTest : public ::testing::Test {
protected:
    lxa_config_t config;
    bool initialized;
    std::string t_dir_path;
    std::string env_dir_path;
    std::string ram_dir_path;
    
    LxaTest() : initialized(false) {
        // Default configuration
        memset(&config, 0, sizeof(config));
        config.headless = true;  // All tests run headless by default
        config.verbose = false;
        config.rootless = true;
    }
    
    virtual ~LxaTest() = default;
    
    /**
     * Set up the test fixture.
     * Override this to customize initialization, but remember to call
     * LxaTest::SetUp() from your override.
     */
    void SetUp() override {
        setenv("LXA_PREFIX", LXA_TEST_PREFIX, 1);

        // Set default paths if not already configured
        if (config.rom_path == nullptr) {
            config.rom_path = FindRomPath();
            if (config.rom_path == nullptr) {
                FAIL() << "Could not find lxa.rom in standard locations";
            }
        }
        
        // Initialize lxa (without setting sys_drive in config to avoid drive/assign conflict)
        int result = lxa_init(&config);
        ASSERT_EQ(result, 0) << "Failed to initialize lxa emulator";
        
        ASSERT_NE(FindSamplesPath(), nullptr) << "Could not find samples directory in standard locations";
        AddSystemAssigns();

        // Map RAM: to a temporary directory
        char ram_dir[] = "/tmp/lxa_test_RAM_XXXXXX";
        if (mkdtemp(ram_dir)) {
            ram_dir_path = ram_dir;
            lxa_add_drive("RAM", ram_dir);
        }

        // Map GADGETS: to the gadget classes directory if found
        const char* gadgets_path = FindGadgetsPath();
        if (gadgets_path) {
            lxa_add_assign("GADGETS", gadgets_path);
        }

        // T: and ENV: are directories of the "Ram Disk" volume, as on
        // Workbench 3.1 (SYS:System is reached through the SYS: assign;
        // "System:" is the boot volume, not an assign)
        if (!ram_dir_path.empty()) {
            std::string t = ram_dir_path + "/T";
            std::string env = ram_dir_path + "/ENV";
            if (mkdir(t.c_str(), 0755) == 0) {
                t_dir_path = t;
                lxa_add_assign("T", t.c_str());
            }
            if (mkdir(env.c_str(), 0755) == 0) {
                env_dir_path = env;
                lxa_add_assign("ENV", env.c_str());
                lxa_add_assign("ENVARC", env.c_str());
            }
        }

        initialized = true;
    }
    
    /**
     * Tear down the test fixture.
     * Override this to customize cleanup, but remember to call
     * LxaTest::TearDown() from your override.
     */
    void TearDown() override {
        if (initialized) {
            lxa_shutdown();
            initialized = false;
        }

        // Cleanup temporary directories
        if (!ram_dir_path.empty()) {
            std::string cmd = "rm -rf " + ram_dir_path;
            system(cmd.c_str());
            ram_dir_path.clear();
        }
        if (!t_dir_path.empty()) {
            std::string cmd = "rm -rf " + t_dir_path;
            system(cmd.c_str());
            t_dir_path.clear();
        }
        if (!env_dir_path.empty()) {
            std::string cmd = "rm -rf " + env_dir_path;
            system(cmd.c_str());
            env_dir_path.clear();
        }
    }
    
    /**
     * Load and run a program with the given arguments.
     * Returns the exit code of the program.
     */
    int RunProgram(const char* path, const char* args = "", int timeout_ms = 5000) {
        EXPECT_TRUE(initialized) << "lxa not initialized";
        
        int result = lxa_load_program(path, args);
        if (result != 0) {
            return result;
        }
        
        return lxa_run_until_exit(timeout_ms);
    }
    
    /**
     * Runs the program that lxa_load_program() started to its end, with the verdict of
     * ExpectPassed().
     */
    void ExpectPassedAtExit(const std::string& program, int timeout_ms, const std::string& passed = "PASS") {
        int result = lxa_run_until_exit(timeout_ms);

        ExpectPassed(program, result, GetOutput(), passed);
    }

    /**
     * Runs a program that checks itself, with the verdict of ExpectPassed().
     */
    void RunTestProgram(const std::string& path, int timeout_ms = 5000, const std::string& args = "",
                        const std::string& passed = "PASS") {
        int result = RunProgram(path.c_str(), args.c_str(), timeout_ms);

        ExpectPassed(path, result, GetOutput(), passed);
    }

    /**
     * Runs until the output has `marker`.  False when the time is over or the program has
     * ended without it.  `cycles`: how often to look.
     */
    bool WaitForOutputContains(const std::string& marker, int timeout_ms = 5000, int cycles = 10000) {
        for (EmuDeadline deadline(timeout_ms); GetOutput().find(marker) == std::string::npos; lxa_run_cycles(cycles))
            if (deadline.Expired())
                return false;
        return true;
    }

    /**
     * Get program output as a string.
     */
    std::string GetOutput() {
        char buffer[65536];
        lxa_get_output(buffer, sizeof(buffer));
        return std::string(buffer);
    }
    
    /**
     * Clear output buffer.
     */
    void ClearOutput() {
        lxa_clear_output();
    }

    /**
     * Force IDCMP_REFRESHWINDOW to all open windows.
     *
     * Sets a flag that the next VBlank handler will consume; triggers
     * deferred-paint apps that wait for a REFRESHWINDOW before drawing.
     * Always follow this call with RunCyclesWithVBlank() to let the
     * redraw happen.
     */
    void ForceFullRedraw() {
        lxa_force_full_redraw();
    }

    /**
     * Run CPU cycles without triggering VBlank.
     * Useful for letting tasks reach WaitPort().
     */
    void RunCycles(int count = 10000) {
        lxa_run_cycles(count);
    }
    
    /**
     * Run cycles with VBlank interrupts.
     * Useful for processing input events through Intuition.
     */
    void RunCyclesWithVBlank(int iterations = 20, int cycles_per_iteration = 50000) {
        for (int i = 0; i < iterations; i++) {
            lxa_trigger_vblank();
            lxa_run_cycles(cycles_per_iteration);
        }
    }

    /**
     * Phase 201: run `frames` VBlank frames of emulated time (20 ms each on
     * the PAL virtual clock).  Prefer this over cycle loops: it states the
     * wait in the units real Amiga software uses (Delay ticks, WaitTOF).
     */
    void RunFrames(int frames) {
        lxa_run_frames(frames);
    }

    /**
     * Phase 201: run until the visible content stops changing (the
     * content-pixel count is identical for `stable_checks` consecutive
     * samples taken `frames_per_check` frames apart), or until
     * `max_frames` have elapsed.  Use this instead of fixed settle loops
     * when an app paints progressively (startup banners, deferred paint).
     * Returns true if the content became stable.
     */
    bool WaitForStableContent(int max_frames = 500, int frames_per_check = 10,
                              int stable_checks = 3) {
        int last = -1, same = 0;
        for (int f = 0; f < max_frames && lxa_is_running(); f += frames_per_check) {
            lxa_run_frames(frames_per_check);
            lxa_flush_display();
            int now = lxa_get_content_pixels();
            if (now == last) {
                if (++same >= stable_checks)
                    return true;
            } else {
                same = 0;
                last = now;
            }
        }
        return false;
    }
    
    /**
     * Wait for a specific number of windows to open.
     */
    bool WaitForWindows(int count, int timeout_ms = 5000) {
        return lxa_wait_windows(count, timeout_ms);
    }
    
    /**
     * Get window information.
     */
    bool GetWindowInfo(int index, lxa_window_info_t* info) {
        return lxa_get_window_info(index, info);
    }

    bool WaitForWindowDrawn(int index = 0, int timeout_ms = 5000) {
        return lxa_wait_window_drawn(index, timeout_ms);
    }

    bool CaptureWindow(const char* filename, int index = 0) {
        return lxa_capture_window(index, filename);
    }

    /**
     * Switch lxa_read_pixel() / CountScreenContent() to read from the given
     * rootless window (0 = first/main window).  In rootless mode each window
     * has its own pixel buffer; after menu operations the active display may
     * have shifted away from the editor window — call this before pixel sampling.
     */
    bool SetActiveWindow(int index = 0) {
        return lxa_set_active_window(index);
    }
    
    /**
     * Inject a mouse click at the given coordinates.
     */
    void Click(int x, int y, int button = LXA_MOUSE_LEFT) {
        lxa_inject_mouse_click(x, y, button);
    }
    
    /**
     * Inject a key press.
     */
    void PressKey(int rawkey, int qualifier = 0) {
        lxa_inject_keypress(rawkey, qualifier);
    }
    
    /**
     * Type a string.
     */
    void TypeString(const char* str) {
        lxa_inject_string(str);
    }

    int GetGadgetCount(int window_index = 0) {
        return lxa_get_gadget_count(window_index);
    }

    bool GetGadgetInfo(int gadget_index, lxa_gadget_info_t* info, int window_index = 0) {
        return lxa_get_gadget_info(window_index, gadget_index, info);
    }

    std::vector<lxa_gadget_info_t> GetGadgets(int window_index = 0) {
        std::vector<lxa_gadget_info_t> gadgets;
        int count = GetGadgetCount(window_index);

        for (int i = 0; i < count; i++) {
            lxa_gadget_info_t info;
            if (GetGadgetInfo(i, &info, window_index)) {
                gadgets.push_back(info);
            }
        }

        return gadgets;
    }

    bool ClickGadget(int gadget_index, int window_index = 0, int button = LXA_MOUSE_LEFT) {
        lxa_gadget_info_t info;
        if (!GetGadgetInfo(gadget_index, &info, window_index)) {
            return false;
        }

        int click_x = info.left + info.width / 2;
        int click_y = info.top + info.height / 2;
        return lxa_inject_mouse_click(click_x, click_y, button);
    }

    /* Phase 131: drain all pending Intuition events from the circular log */
    std::vector<lxa_intui_event_t> DrainEvents() {
        lxa_intui_event_t buf[LXA_EVENT_LOG_SIZE];
        int n = lxa_drain_intui_events(buf, LXA_EVENT_LOG_SIZE);
        return std::vector<lxa_intui_event_t>(buf, buf + n);
    }

    /* Phase 131: return number of pending events without draining */
    int PendingEventCount() {
        return lxa_intui_event_count();
    }

    /* Phase 131: obtain a snapshot of the MenuStrip attached to a window */
    lxa_menu_strip_t *GetMenuStrip(int window_index = 0) {
        return lxa_get_menu_strip(window_index);
    }

    /* Phase 131: convenience — return top-level menu names for a window */
    std::vector<std::string> GetMenuNames(int window_index = 0) {
        std::vector<std::string> names;
        lxa_menu_strip_t *strip = lxa_get_menu_strip(window_index);
        if (!strip) return names;
        int count = lxa_get_menu_count(strip);
        for (int i = 0; i < count; i++) {
            lxa_menu_info_t info;
            if (lxa_get_menu_info(strip, i, -1, -1, &info)) {
                names.push_back(std::string(info.name));
            }
        }
        lxa_free_menu_strip(strip);
        return names;
    }
};

/**
 * Test fixture for window-based tests.
 * Automatically waits for a window to open during setup.
 */
class LxaWindowTest : public LxaTest {
protected:
    lxa_window_info_t window_info;
    
    void SetUp() override {
        LxaTest::SetUp();
        // Subclasses should load their program and wait for windows
    }

    /**
     * Auto-capture the current screen state after every test.
     * The file is named <TestSuite>-<TestName>.png and written to
     * LXA_SCREENSHOTS_DIR.  It always overwrites the previous run so
     * the folder stays current.
     */
    void TearDown() override {
        if (initialized) {
            const ::testing::TestInfo* ti =
                ::testing::UnitTest::GetInstance()->current_test_info();
            if (ti) {
                std::string suite = ti->test_suite_name();
                std::string test  = ti->name();
                // Replace characters that are awkward in file names
                for (char& c : suite) if (c == '/' || c == ' ') c = '_';
                for (char& c : test)  if (c == '/' || c == ' ') c = '_';
                SaveScreenshot(suite + "-" + test);
            }
        }
        LxaTest::TearDown();
    }
};

/**
 * Test fixture for interactive UI tests.
 * Provides additional helpers for UI interaction.
 */
class LxaUITest : public LxaWindowTest {
protected:
    /**
     * Wait for task to reach WaitPort() before injecting events.
     */
    void WaitForEventLoop(int cycles = 200, int cycles_per_iteration = 10000) {
        for (int i = 0; i < cycles; i++) {
            RunCycles(cycles_per_iteration);
        }
    }
    
    /**
     * Read pixel color at given coordinates.
     */
    int ReadPixel(int x, int y) {
        int pen;
        if (lxa_read_pixel(x, y, &pen)) {
            return pen;
        }
        return -1;
    }
    
    /**
     * Read RGB pixel values at given coordinates.
     */
    bool ReadPixelRGB(int x, int y, uint8_t* r, uint8_t* g, uint8_t* b) {
        return lxa_read_pixel_rgb(x, y, r, g, b);
    }
    
    /**
     * Count non-background pixels in a region.
     */
    int CountContentPixels(int x1, int y1, int x2, int y2, int bg_color = 0) {
        lxa_flush_display();  /* sync planar→chunky before reading */
        int count = 0;
        for (int y = y1; y <= y2; y++) {
            for (int x = x1; x <= x2; x++) {
                int pen;
                if (lxa_read_pixel(x, y, &pen) && pen != bg_color) {
                    count++;
                }
            }
        }
        return count;
    }
};

} // namespace testing
} // namespace lxa

#endif // LXA_TEST_H
