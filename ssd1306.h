//---------------------------------------------------------------------------

#pragma once
#include "javelin/font/text_alignment.h"
#include "javelin/split/split.h"
#include "javelin/stroke.h"

//---------------------------------------------------------------------------

struct Font;
enum class FontId : uint32_t;

//---------------------------------------------------------------------------

#if JAVELIN_DISPLAY_DRIVER == 1306

class Ssd1306 {
public:
  static void Initialize();
  static void PrintInfo();

  static void Update();

  static void DrawPaperTape(int displayId, const StenoStroke *strokes,
                            size_t length);
  static void DrawStenoLayout(int displayId, StenoStroke stroke);
  static void DrawText(int displayId, int x, int y, const Font *font,
                       TextAlignment alignment, const char *text);

  static void RegisterMasterHandlers();
  static void RegisterSlaveHandlers();

private:
  class Ssd1306Availability;
  class Ssd1306Control;
  class Ssd1306Data;

  static uint16_t dmaBuffer[JAVELIN_DISPLAY_SCREEN_WIDTH *
                                JAVELIN_DISPLAY_SCREEN_HEIGHT / 8 +
                            1];

  static bool IsI2cTxReady();
  static void WaitForI2cTxReady();

  static void SendCommandListDma(const uint8_t *commands, size_t length);
  static bool SendCommandList(const uint8_t *commands, size_t length);
  static bool SendCommand(uint8_t command);
  static void SendDmaBuffer(size_t count);

  static Ssd1306Data &GetInstance();
#if JAVELIN_SPLIT
  static Ssd1306Data instances[2];
#else
  static Ssd1306Data instances[1];
#endif

  friend class Display;
};

#else

class Ssd1306 {
public:
  static void Initialize() {}
  static void PrintInfo() {}
  static void DrawPaperTape() {}

  static void Update() {}

  static void RegisterMasterHandlers() {}
  static void RegisterSlaveHandlers() {}
};

#endif

//---------------------------------------------------------------------------
