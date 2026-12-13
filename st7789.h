//---------------------------------------------------------------------------

#pragma once
#include "javelin/font/text_alignment.h"
#include "javelin/split/split.h"
#include "javelin/stroke.h"

//---------------------------------------------------------------------------

struct Font;
enum class FontId : uint32_t;
enum class St7789Command : uint8_t;

//---------------------------------------------------------------------------

#if JAVELIN_DISPLAY_DRIVER == 7789

class St7789 {
public:
  static void Initialize();
  static void PrintInfo();

  static void Update();

  static void DrawPaperTape(int displayId, const StenoStroke *strokes,
                            size_t length);
  static void DrawStenoLayout(int displayId, StenoStroke stroke);
  static void DrawText(int displayId, int x, int y, const Font *font,
                       TextAlignment alignment, const char *text);

  static void RunConwayStep(int displayId);

  static void RegisterMasterHandlers();
  static void RegisterSlaveHandlers();

private:
  class St7789Availability;
  class St7789Control;
  class St7789Data;

  static void SendCommand(St7789Command command, const void *data = nullptr,
                          size_t length = 0);
  static void SetLR(uint32_t left, uint32_t right);
  static void SetTB(uint32_t top, uint32_t bottom);

  static St7789Data &GetInstance();
#if JAVELIN_SPLIT
  static St7789Data instances[2];
#else
  static St7789Data instances[1];
#endif

  friend class Display;
};

#else

class St7789 {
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
