/**
 * graphics_gtest.cpp - Google Test suite for Graphics library functions
 */

#include "lxa_test.h"

using namespace lxa::testing;

class GraphicsTest : public LxaTest {
protected:
    void SetUp() override {
        LxaTest::SetUp();
    }

    void RunGraphicsTest(const char* name, int timeout_ms = 5000, const char* passed = "PASS") {
        RunTestProgram("SYS:Tests/Graphics/" + std::string(name), timeout_ms, "", passed);
    }
};

TEST_F(GraphicsTest, AllocRaster) { RunGraphicsTest("AllocRaster"); }
TEST_F(GraphicsTest, AllocBitMap) { RunGraphicsTest("AllocBitMap"); }
TEST_F(GraphicsTest, AreaEllipse) { RunGraphicsTest("AreaEllipse"); }
TEST_F(GraphicsTest, AreaFill) { RunGraphicsTest("AreaFill"); }
TEST_F(GraphicsTest, AreaGuard) { RunGraphicsTest("AreaGuard", 120000); }
TEST_F(GraphicsTest, BltBitMap) { RunGraphicsTest("BltBitMap"); }
TEST_F(GraphicsTest, BlitterQueue) { RunGraphicsTest("BlitterQueue"); }
TEST_F(GraphicsTest, BltBitMapRastPort) { RunGraphicsTest("BltBitMapRastPort"); }
TEST_F(GraphicsTest, BltMaskBitMapRastPort) { RunGraphicsTest("BltMaskBitMapRastPort"); }
TEST_F(GraphicsTest, BitMapUtils) { RunGraphicsTest("BitMapUtils"); }
TEST_F(GraphicsTest, BltPattern) { RunGraphicsTest("BltPattern"); }
TEST_F(GraphicsTest, ClipBlit) { RunGraphicsTest("ClipBlit"); }
TEST_F(GraphicsTest, ColorsPens) { RunGraphicsTest("ColorsPens"); }
TEST_F(GraphicsTest, Copper) { RunGraphicsTest("Copper"); }
TEST_F(GraphicsTest, DisplayViewPort) { RunGraphicsTest("DisplayViewPort"); }
TEST_F(GraphicsTest, DiskfontContents) { RunGraphicsTest("DiskfontContents"); }
TEST_F(GraphicsTest, DiskfontExt) { RunGraphicsTest("DiskfontExt"); }
TEST_F(GraphicsTest, DrawEllipse) { RunGraphicsTest("DrawEllipse"); }
TEST_F(GraphicsTest, Flood) { RunGraphicsTest("Flood"); }
TEST_F(GraphicsTest, HwBlitter) { RunGraphicsTest("HwBlitter"); }
TEST_F(GraphicsTest, InitBitMap) { RunGraphicsTest("InitBitMap"); }
TEST_F(GraphicsTest, InitRastPort) { RunGraphicsTest("InitRastPort"); }
TEST_F(GraphicsTest, LayerClipping) { RunGraphicsTest("LayerClipping"); }
TEST_F(GraphicsTest, LineDraw) { RunGraphicsTest("LineDraw"); }
TEST_F(GraphicsTest, MonitorList) { RunGraphicsTest("MonitorList"); }
TEST_F(GraphicsTest, PenState) { RunGraphicsTest("PenState"); }
TEST_F(GraphicsTest, PixelArray8) { RunGraphicsTest("PixelArray8"); }
TEST_F(GraphicsTest, PixelOps) { RunGraphicsTest("PixelOps"); }
TEST_F(GraphicsTest, PolyDraw) { RunGraphicsTest("PolyDraw"); }
TEST_F(GraphicsTest, RectFill) { RunGraphicsTest("RectFill"); }

/* against a loop over pixels; the argument is the limit for a 550x50 fill in E clock
 * ticks (byte by byte: 5400, inverting 8700) */
TEST_F(GraphicsTest, FillEdges) {
    RunTestProgram("SYS:Tests/Graphics/FillEdges", 120000, "3200 5200", "PASS: the end");
}
TEST_F(GraphicsTest, Regions) { RunGraphicsTest("Regions"); }
TEST_F(GraphicsTest, RegionsExt) { RunGraphicsTest("RegionsExt"); }
TEST_F(GraphicsTest, SpritesGels) { RunGraphicsTest("SpritesGels"); }
TEST_F(GraphicsTest, RPAttrs) { RunGraphicsTest("RPAttrs"); }
TEST_F(GraphicsTest, EllipseEnds) { RunGraphicsTest("EllipseEnds", 60000, "PASS: the end"); }
TEST_F(GraphicsTest, SetRast) { RunGraphicsTest("SetRast"); }
TEST_F(GraphicsTest, TextExtent) { RunGraphicsTest("TextExtent"); }
TEST_F(GraphicsTest, TextRender) { RunGraphicsTest("TextRender"); }
TEST_F(GraphicsTest, TextSmall) { RunGraphicsTest("TextSmall"); }

int main(int argc, char **argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
