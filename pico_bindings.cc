//---------------------------------------------------------------------------

#include "auto_draw.h"
#include "console_report_buffer.h"
#include "javelin/asset_manager.h"
#include "javelin/build_date.h"
#include "javelin/button_script_manager.h"
#include "javelin/clock.h"
#include "javelin/common/cycle_count.h"
#include "javelin/common/parameter.h"
#include "javelin/config_block.h"
#include "javelin/console.h"
#include "javelin/console_input_buffer.h"
#include "javelin/dictionary/debug_dictionary.h"
#include "javelin/dictionary/dictionary.h"
#include "javelin/dictionary/dictionary_definition.h"
#include "javelin/dictionary/dictionary_list.h"
#include "javelin/dictionary/reverse_auto_suffix_dictionary.h"
#include "javelin/dictionary/reverse_map_dictionary.h"
#include "javelin/dictionary/reverse_prefix_dictionary.h"
#include "javelin/dictionary/reverse_suffix_dictionary.h"
#include "javelin/dictionary/unicode_dictionary.h"
#include "javelin/dictionary/user_dictionary.h"
#include "javelin/engine.h"
#include "javelin/font/monochrome/font.h"
#include "javelin/hal/bootloader.h"
#include "javelin/hal/connection.h"
#include "javelin/hal/display.h"
#include "javelin/hal/rgb.h"
#include "javelin/hal/rtc.h"
#include "javelin/host_layout.h"
#include "javelin/orthography.h"
#include "javelin/processor/all_up.h"
#include "javelin/processor/first_up.h"
#include "javelin/processor/gemini.h"
#include "javelin/processor/jeff_modifiers.h"
#include "javelin/processor/paper_tape.h"
#include "javelin/processor/passport.h"
#include "javelin/processor/passthrough.h"
#include "javelin/processor/plover_hid.h"
#include "javelin/processor/procat.h"
#include "javelin/processor/processor_list.h"
#include "javelin/processor/repeat.h"
#include "javelin/processor/tx_bolt.h"
#include "javelin/script_byte_code.h"
#include "javelin/script_storage.h"
#include "javelin/split/split_console.h"
#include "javelin/static_allocate.h"
#include "javelin/system.h"
#include "javelin/word_list.h"
#include "main_report_builder.h"
#include "pico_encoder_state.h"
#include "pico_split.h"
#include "pinnacle.h"
#include "ssd1306.h"
#include "st7789.h"

#include <hardware/clocks.h>
#include <hardware/flash.h>
#include <hardware/spi.h>
#include <hardware/timer.h>
#include <hardware/watchdog.h>
#include <malloc.h>
#include <pico/time.h>
#include <tusb.h>

#include JAVELIN_BOARD_CONFIG

//---------------------------------------------------------------------------

#define TRACE_RELEASE_PROCESSING_TIME 0
#define ENABLE_DEBUG_COMMAND 0
#define ENABLE_EXTRA_INFO 0
#define ENABLE_TIME_COMMAND 1

//---------------------------------------------------------------------------

#if JAVELIN_USE_EMBEDDED_STENO
#if JAVELIN_USE_USER_DICTIONARY
static StenoUserDictionaryData
    userDictionaryLayout((const uint8_t *)STENO_USER_DICTIONARY_ADDRESS,
                         STENO_USER_DICTIONARY_SIZE);
static JavelinStaticAllocate<StenoUserDictionary> userDictionaryContainer;
#endif
#endif

static PaperTape paperTape;
static StenoGemini gemini(&paperTape);
static StenoTxBolt txBolt(&paperTape);
static StenoPassport passport(&paperTape);
static StenoProcat procat(&paperTape);
static StenoPloverHid ploverHid(&paperTape);
static StenoProcessorElement *processors;

#if JAVELIN_DISPLAY_DRIVER
static JavelinStaticAllocate<StenoStrokeCapture> &passthroughContainer =
    StenoStrokeCapture::container;
#else
static JavelinStaticAllocate<StenoPassthrough> passthroughContainer;
#endif

#if JAVELIN_USE_EMBEDDED_STENO
static JavelinStaticAllocate<StenoDictionaryList> dictionaryListContainer;
static JavelinStaticAllocate<StenoJeffModifiers> jeffModifiersContainer;

static JavelinStaticAllocate<StenoCompiledOrthography>
    compiledOrthographyContainer;
static JavelinStaticAllocate<StenoReverseMapDictionary>
    reverseMapDictionaryContainer;
static JavelinStaticAllocate<StenoReversePrefixDictionary>
    reversePrefixDictionaryContainer;
static JavelinStaticAllocate<StenoReverseSuffixDictionary>
    reverseSuffixDictionaryContainer;
static JavelinStaticAllocate<StenoReverseAutoSuffixDictionary>
    reverseAutoSuffixForSuffixDictionaryContainer;
static JavelinStaticAllocate<StenoReverseAutoSuffixDictionary>
    reverseAutoSuffixDictionaryContainer;
static StenoProcessorElement *engineElement;
#endif

static JavelinStaticAllocate<StenoFirstUp> firstUpContainer;
static JavelinStaticAllocate<StenoAllUp> allUpContainer;
static JavelinStaticAllocate<StenoRepeat> repeatContainer;
static JavelinStaticAllocate<StenoPassthrough> triggerContainer;

extern "C" char __data_start__[], __data_end__[];
extern "C" char __bss_start__[], __bss_end__[];

static void PrintInfo_Binding(void *context, const char *commandLine) {
  Console::Printf("System\n");
  const uint32_t systemClockMhz =
      frequency_count_mhz(CLOCKS_FC0_SRC_VALUE_CLK_SYS);

#if JAVELIN_PICO_PLATFORM == 2350
#if __riscv
  Console::Printf("  SoC: RP2350 RISC-V %u MHz\n", systemClockMhz);
#else
  Console::Printf("  SoC: RP2350 ARM %u MHz\n", systemClockMhz);
#endif
#elif JAVELIN_PICO_PLATFORM == 2040
  Console::Printf("  SoC: RP2040 %u MHz\n", systemClockMhz);
#else
#error Unsupported platform
#endif

  const uint32_t uptime = Clock::GetMilliseconds();
  const uint32_t totalSeconds = uptime / 1000;
  const uint32_t microseconds = uptime % 1000;
  const uint32_t totalMinutes = totalSeconds / 60;
  const uint32_t seconds = totalSeconds % 60;
  const uint32_t totalHours = totalMinutes / 60;
  const uint32_t minutes = totalMinutes % 60;
  const uint32_t days = totalHours / 24;
  const uint32_t hours = totalHours % 24;
  Console::Printf("  Uptime: %ud %uh %um %0u.%03us\n", days, hours, minutes,
                  seconds, microseconds);
  // Console::Printf("  Chip version: %u\n", rp2040_chip_version());
  // Console::Printf("  ROM version: %u\n", rp2040_rom_version());

  const uint32_t interrupts = save_and_disable_interrupts();
  uint8_t serialId[8];
  flash_get_unique_id(serialId);
  restore_interrupts(interrupts);

  Console::Printf("  Serial number: ");
  for (size_t i = 0; i < 8; ++i) {
    Console::Printf("%02x", serialId[i]);
  }
  Console::Printf("\n");
  Console::Printf("  Firmware: Javelin %s\n", GetBuildDate());
  Console::Printf("  Configuration: " JAVELIN_BOARD "\n");
  Console::Printf("  ");
  MainReportBuilder::instance.PrintInfo();

#if ENABLE_EXTRA_INFO
  Connection::PrintInfo();
#endif

  Console::Printf("Memory\n");
  Console::Printf("  Static: %zu (%zu data, %zu bss)\n",
                  __bss_end__ - __data_start__, __data_end__ - __data_start__,
                  __bss_end__ - __bss_start__);
  const struct mallinfo info = mallinfo();
  Console::Printf("  Dynamic: %zu (%zu used, %zu free)\n", info.arena,
                  info.uordblks, info.fordblks);
  Console::Printf("  Total: %zu\n", info.arena + __bss_end__ - __data_start__);

  Flash::PrintInfo();
  HidReportBufferBase::PrintInfo();
#if JAVELIN_SPLIT
  Console::Printf("Split\n");
  PicoSplit::PrintInfo();
  Split::PrintPacketTypeInfo();
#endif

#if ENABLE_EXTRA_INFO
  ButtonScriptManager::GetInstance().PrintInfo();
  Pinnacle::PrintInfo();
#endif

  if (PicoSplit::IsMaster()) {
#if ENABLE_EXTRA_INFO
    // The slave will always just print "Screen: present, present" here.
    // Rather than print incorrect info, don't print anything on the slave at
    // all.
    Ssd1306::PrintInfo();
    St7789::PrintInfo();
#endif

    Console::Printf("Processing chain\n");
    processors->PrintInfo();
#if JAVELIN_USE_EMBEDDED_STENO
    Console::Printf("Text block: %zu bytes\n",
                    STENO_MAP_DICTIONARY_COLLECTION_ADDRESS->textBlock.count);
#endif
  }
  Console::Write("\n", 1);
}

void Restart_Binding(void *context, const char *commandLine) {
  watchdog_reboot(0, 0, 0);
}

void SetStenoTrigger(void *context, const char *commandLine) {
  const char *trigger = strchr(commandLine, ' ');
  if (!trigger) {
    Console::Printf("ERR No trigger specified\n\n");
    return;
  }

  ++trigger;
  if (Str::Eq(trigger, "all_up")) {
    triggerContainer->SetNext(&allUpContainer.value);
  } else if (Str::Eq(trigger, "first_up")) {
    triggerContainer->SetNext(&firstUpContainer.value);
  } else {
    Console::Printf("ERR Unable to set trigger mode: \"%s\"\n\n", trigger);
    return;
  }

  Console::SendOk();
  ButtonScriptManager::ExecuteScript(ButtonScriptId::STENO_MODE_UPDATE);
}

void Time_Binding(void *context, const char *commandLine) {
  const char *p = strchr(commandLine, ' ');
  if (p == nullptr) {
    Console::Printf("ERR No command specified\n\n");
    return;
  }

  ++p;
  CycleCount::Enable();
  const uint32_t t0 = CycleCount::Read();
  Console::RunCommand(p, ConsoleWriter::instance);
  const uint32_t t1 = CycleCount::Read();

  const uint32_t delta = CycleCount::Delta(t0, t1);
  CycleCount::Disable();

  const uint32_t systemClockMhz =
      frequency_count_mhz(CLOCKS_FC0_SRC_VALUE_CLK_SYS);
  Console::Printf("Time: %u cycles, %u µs\n\n", delta, delta / systemClockMhz);
}

static const ParameterData PARAMETER_DATA[] = {
#if JAVELIN_ANALOG_INPUT
    {"analog_input_count", (void *)ANALOG_INPUT_COUNT},
#else
    {"analog_input_count", (void *)0},
#endif
    {"button_count", (void *)BUTTON_COUNT},
#if JAVELIN_USE_EMBEDDED_STENO
    {"dictionary_address", STENO_MAP_DICTIONARY_COLLECTION_ADDRESS},
#endif
#if JAVELIN_ENCODER
    {"encoder_count", (void *)JAVELIN_ENCODER_COUNT},
#else
    {"encoder_count", (void *)0},
#endif
    {"flash_memory_address", (void *)0x10000000},
#if JAVELIN_USE_EMBEDDED_STENO
    {"host_layouts_address", (void *)HOST_LAYOUTS_ADDRESS},
    {"host_layouts_version", (void *)HOST_LAYOUTS_VERSION},
    {"maximum_dictionary_size", (void *)MAXIMUM_MAP_DICTIONARY_SIZE},
    {"maximum_host_layouts_size", (void *)MAXIMUM_HOST_LAYOUTS_SIZE},
#endif
    {"maximum_script_size", (void *)MAXIMUM_BUTTON_SCRIPT_SIZE},
#if JAVELIN_USE_SCRIPT_STORAGE
    {"maximum_script_storage_size", (void *)MAXIMUM_SCRIPT_STORAGE_SIZE},
#endif
#if JAVELIN_POINTER
    {"pointer_count", (void *)JAVELIN_POINTER_COUNT},
#else
    {"pointer_count", (void *)0},
#endif
    {"script_address", SCRIPT_BYTE_CODE},
    {"script_byte_code_version", (void *)SCRIPT_BYTE_CODE_VERSION},
#if JAVELIN_USE_SCRIPT_STORAGE
    {"script_storage_address", SCRIPT_STORAGE_ADDRESS},
#endif
};

#if defined(JAVELIN_SCRIPT_CONFIGURATION)
static void PrintScriptConfiguration_Binding() {
  Console::Printf(JAVELIN_SCRIPT_CONFIGURATION "\n");
}
#endif

// clang-format off
#define STR2(x) #x
#define STR(x) STR2(x)
static void PrintScriptHeader_Binding() {
  Console::Printf(
#if JAVELIN_RGB
      "const JAVELIN_HAS_RGB = 1;"
#endif
#if JAVELIN_DISPLAY_DRIVER
      "const JAVELIN_HAS_DISPLAY = 1;"
      "const JAVELIN_DISPLAY_WIDTH = " STR(JAVELIN_CANVAS_WIDTH) ";" //
      "const JAVELIN_DISPLAY_HEIGHT = " STR(JAVELIN_CANVAS_HEIGHT) ";" //
#endif
      "\n"
  );
}
// clang-format on

struct StenoModeData {
  StenoProcessorElement *processor;
  const char *name;
};

const StenoModeData STENO_MODE_DATA[] = {
    {&gemini, "gemini"},        //
    {&txBolt, "tx_bolt"},       //
    {&passport, "passport"},    //
    {&procat, "procat"},        //
    {&ploverHid, "plover_hid"}, //
};

static void PrintStenoMode_Binding() {
  const StenoProcessorElement *processor = passthroughContainer->GetNext();

#if JAVELIN_USE_EMBEDDED_STENO
  if (processor == engineElement) {
    Console::Printf("embedded\n");
    return;
  }
#endif

  for (const StenoModeData &data : STENO_MODE_DATA) {
    if (processor == data.processor) {
      Console::Printf("%s\n", data.name);
      return;
    }
  }

  Console::Printf("ERR Internal consistency error\n");
}

bool SetStenoMode(const char *name) {
  for (const StenoModeData &data : STENO_MODE_DATA) {
    if (Str::Eq(name, data.name)) {
      passthroughContainer->SetNext(data.processor);
      return true;
    }
  }
  return false;
}

void SetStenoMode(void *context, const char *commandLine) {
  const char *stenoMode = strchr(commandLine, ' ');
  if (!stenoMode) {
    Console::Printf("ERR No steno mode specified\n\n");
    return;
  }

  ++stenoMode;
#if JAVELIN_USE_EMBEDDED_STENO
  if (Str::Eq(stenoMode, "embedded")) {
    passthroughContainer->SetNext(engineElement);
  } else
#endif
      if (!SetStenoMode(stenoMode)) {
    Console::Printf("ERR Unable to set steno mode: \"%s\"\n\n", stenoMode);
    return;
  }

  Console::SendOk();
  ButtonScriptManager::ExecuteScript(ButtonScriptId::STENO_MODE_UPDATE);
}

#if JAVELIN_USE_EMBEDDED_STENO
static void PrintStenoSystem_Binding() {
  Console::Printf("%s\n", SYSTEM_ADDRESS->layout);
}
#endif

static void PrintStenoTrigger_Binding() {
  const StenoProcessorElement *trigger = triggerContainer->GetNext();
  if (trigger == &allUpContainer.value) {
    Console::Printf("all_up\n");
  } else if (trigger == &firstUpContainer.value) {
    Console::Printf("first_up\n");
  } else {
    Console::Printf("ERR Internal consistency error\n");
  }
}

static constexpr DynamicParameterData DYNAMIC_PARAMETER_DATA[] = {
    {"available_asset_storage", &AssetManager::PrintFreeSize_Binding},
#if JAVELIN_USE_HOST_LAYOUT
    {"available_host_layouts", &HostLayouts::PrintAvailableHostLayouts_Binding},
#endif
    {"date_time", &RTC::PrintDateTime_Binding},
    {"date_time_valid", &RTC::PrintDateTimeValid_Binding},
    {"firmware_build_date", &PrintFirmwareBuildDate_Binding},
#if JAVELIN_USE_HOST_LAYOUT
    {"host_layout", &HostLayouts::PrintHostLayout_Binding},
#endif
    {"keyboard_protocol", &MainReportBuilder::GetKeyboardProtocol_Binding},
#if defined(JAVELIN_SCRIPT_CONFIGURATION)
    {"script_configuration", &PrintScriptConfiguration_Binding},
#endif
    {"script_event_history", &ButtonScriptManager::PrintEventHistory_Binding},
    {"script_header", &PrintScriptHeader_Binding},
#if JAVELIN_USE_SCRIPT_STORAGE
    {"script_storage", &ScriptStorageData::PrintScriptStorage_Binding},
#endif
#if JAVELIN_USE_EMBEDDED_STENO
    {"space_position", &StenoEngine::PrintSpacePosition_Binding},
#endif
    {"steno_mode", &PrintStenoMode_Binding},
#if JAVELIN_USE_EMBEDDED_STENO
    {"steno_system", &PrintStenoSystem_Binding},
#endif
    {"steno_trigger", &PrintStenoTrigger_Binding},
#if JAVELIN_USE_EMBEDDED_STENO
    {"stroke_count", &StenoEngine::PrintStrokeCount_Binding},
#endif
};

#include "javelin/common/parameter.inc"

#if ENABLE_DEBUG_COMMAND

uint32_t debugValue;
void Debug_Binding(void *context, const char *commandLine) {
  const char *param = strchr(commandLine, ' ');
  int command = 0;
  if (param) {
    Str::ParseInteger(&command, param + 1);
  }

  Console::Printf("Debug command: %d\n\n", command);
  switch (command) {
  case 0:
    Console::Printf("Debug value: %u\n\n", debugValue);
    break;
  }
}
#endif

#if JAVELIN_USE_WATCHDOG
uint32_t watchdogData[8];
void Watchdog_Binding(void *context, const char *commandLine) {
  Console::Printf("Watchdog scratch\n");
  for (int i = 0; i < 8; ++i) {
    Console::Printf("  %d: %08x\n", i, watchdogData[i]);
  }
  Console::Printf("\n");
}
#endif

void InitCommonCommands() {
  Console &console = Console::instance;
  console.RegisterCommand("info", "Prints system information",
                          PrintInfo_Binding, nullptr);
  console.RegisterCommand("restart", "Restarts the device", Restart_Binding,
                          nullptr);
  console.RegisterCommand("get_parameter",
                          "Gets the value of the specified parameter",
                          GetParameter_Binding, nullptr);
  console.RegisterCommand("list_parameters",
                          "Lists all available parameter names",
                          ListParameters_Binding, nullptr);

  RTC::AddConsoleCommands(console);
  Flash::AddConsoleCommands(console);

#if ENABLE_TIME_COMMAND
  console.RegisterCommand("time", "Measures execution time of command",
                          &Time_Binding, nullptr);
#endif

  Rgb::AddConsoleCommands(console);
  Bootloader::AddConsoleCommands(console);
  ButtonScriptManager::GetInstance().AddConsoleCommands(console);

#if JAVELIN_USE_EMBEDDED_STENO
  const intptr_t endOfDictionaryData =
      intptr_t(STENO_MAP_DICTIONARY_COLLECTION_ADDRESS->GetEndOfData());
  const intptr_t endOfDictionaryDataAligned =
      (endOfDictionaryData + Flash::BLOCK_SIZE - 1) & -Flash::BLOCK_SIZE;

  if (endOfDictionaryDataAligned < ASSET_STORAGE_END_ADDRESS) {
    AssetManager::Initialize(
        endOfDictionaryDataAligned,
        ASSET_STORAGE_END_ADDRESS - endOfDictionaryDataAligned,
        STENO_MAP_DICTIONARY_COLLECTION_ADDRESS->timestamp);
  }
#else
  AssetManager::Initialize(
      ASSET_STORAGE_START_ADDRESS,
      ASSET_STORAGE_END_ADDRESS - ASSET_STORAGE_START_ADDRESS, 0);
#endif
  AssetManager::AddConsoleCommands(console);

#if JAVELIN_USE_WATCHDOG
  console.RegisterCommand("watchdog", "Show watchdog scratch registers",
                          Watchdog_Binding, nullptr);
#endif

#if ENABLE_DEBUG_COMMAND
  console.RegisterCommand("debug", "Runs debug code", Debug_Binding, nullptr);
#endif

#if JAVELIN_ENCODER
  console.RegisterCommand(
      "set_encoder_configuration", "Sets encoder configuration. ",
      &PicoEncoderState::SetEncoderConfiguration_Binding, nullptr);
#endif
}

void InitJavelinSlave() {
  InitCommonCommands();
  Console &console = Console::instance;
#if JAVELIN_SPLIT
  ConsoleInputBuffer::AddConsoleCommands(console);
#endif
}

void InitJavelinMaster() {
  const StenoConfigBlock *const config = STENO_CONFIG_BLOCK_ADDRESS;

  MainReportBuilder::instance.SetConfiguration(config->hidCompatibilityMode);

#if JAVELIN_USE_HOST_LAYOUT
  HostLayouts::SetData(*HOST_LAYOUTS_ADDRESS);
#endif

#if JAVELIN_USE_EMBEDDED_STENO
  WordList::instance.SetData(*(const WordListData *)STENO_WORD_LIST_ADDRESS);
  StenoStroke::SetLanguage(SYSTEM_ADDRESS->keys);

  memcpy(StenoKeyState::STROKE_BIT_INDEX_LOOKUP, config->keyMap,
         sizeof(config->keyMap));

  // Setup dictionary list.
  List<StenoDictionaryListEntry> dictionaries;
  // dictionaries.Add(
  //     StenoDictionaryListEntry(&StenoDebugDictionary::instance, true));

#if JAVELIN_USE_USER_DICTIONARY
  StenoUserDictionary *userDictionary =
      new (userDictionaryContainer) StenoUserDictionary(userDictionaryLayout);
  dictionaries.Add(StenoDictionaryListEntry(userDictionary, true));
#endif

  STENO_MAP_DICTIONARY_COLLECTION_ADDRESS->AddDictionariesToList(dictionaries);

  dictionaries.Add(
      StenoDictionaryListEntry(&StenoUnicodeDictionary::instance, true));

  new (dictionaryListContainer)
      StenoDictionaryList((List<StenoDictionaryListEntry> &&)dictionaries);
  new (compiledOrthographyContainer)
      StenoCompiledOrthography(SYSTEM_ADDRESS->orthography);

  StenoDictionary *dictionary = &dictionaryListContainer.value;
  if (STENO_MAP_DICTIONARY_COLLECTION_ADDRESS->hasReverseLookup) {
    dictionary = new (reverseMapDictionaryContainer) StenoReverseMapDictionary(
        dictionary, (const uint8_t *)STENO_MAP_DICTIONARY_COLLECTION_ADDRESS,
        STENO_MAP_DICTIONARY_COLLECTION_ADDRESS->textBlock);

    new (reverseAutoSuffixForSuffixDictionaryContainer)
        StenoReverseAutoSuffixDictionary(dictionary,
                                         compiledOrthographyContainer);

    dictionary =
        new (reverseSuffixDictionaryContainer) StenoReverseSuffixDictionary(
            dictionary,
            (const uint8_t *)STENO_MAP_DICTIONARY_COLLECTION_ADDRESS,
            SYSTEM_ADDRESS->orthography.reverseSuffixes,
            compiledOrthographyContainer,
            &reverseAutoSuffixForSuffixDictionaryContainer.value,
            STENO_MAP_DICTIONARY_COLLECTION_ADDRESS->suffixes);

    dictionary = new (reverseAutoSuffixDictionaryContainer)
        StenoReverseAutoSuffixDictionary(dictionary,
                                         compiledOrthographyContainer);

    dictionary =
        new (reversePrefixDictionaryContainer) StenoReversePrefixDictionary(
            dictionary,
            (const uint8_t *)STENO_MAP_DICTIONARY_COLLECTION_ADDRESS,
            STENO_MAP_DICTIONARY_COLLECTION_ADDRESS->prefixes);

    dictionary = dictionaryListContainer->CreateCacheDictionary(dictionary);
  }

  // Set up processors.
  StenoEngine *engine = new (StenoEngine::container)
      StenoEngine(*dictionary, SYSTEM_ADDRESS, compiledOrthographyContainer,
                  SYSTEM_ADDRESS->undoStroke,
#if JAVELIN_USE_USER_DICTIONARY
                  userDictionary
#else
                  nullptr
#endif
      );

  engine->SetSpaceAfter(config->useSpaceAfter);
#endif

  InitCommonCommands();
  Console &console = Console::instance;

  console.RegisterCommand(
      "set_steno_mode",
#if JAVELIN_USE_EMBEDDED_STENO
      "Sets the current steno mode [\"embedded\", "
#else
      "Sets the current steno mode ["
#endif
      "\"gemini\", \"tx_bolt\", \"passport\", \"procat\", \"plover_hid\"]",
      SetStenoMode, nullptr);

  console.RegisterCommand(
      "set_steno_trigger",
      "Sets the current steno trigger [\"first_up\", \"all_up\"]",
      SetStenoTrigger, nullptr);
  MainReportBuilder::instance.AddConsoleCommands(console);
#if JAVELIN_USE_HOST_LAYOUT

  HostLayouts::AddConsoleCommands(console);
#endif
#if JAVELIN_USE_EMBEDDED_STENO
  engine->AddConsoleCommands(console);
  console.RegisterCommand("print_system", "Prints stenography system data",
                          &StenoSystem::Print_Binding, (void *)SYSTEM_ADDRESS);
#endif

#if JAVELIN_USE_EMBEDDED_STENO
#if JAVELIN_USE_USER_DICTIONARY
  userDictionary->AddConsoleCommands(console);
#endif

  StenoProcessorElement *processorElement = engine;
  if (config->useJeffModifiers) {
    processorElement =
        new (jeffModifiersContainer) StenoJeffModifiers(*processorElement);
  }
  engineElement = processorElement;
#else
  StenoProcessorElement *processorElement = &gemini;
#endif
#if JAVELIN_DISPLAY_DRIVER
  processorElement =
      new (passthroughContainer) StenoStrokeCapture(processorElement);
#else
  processorElement =
      new (passthroughContainer) StenoPassthrough(processorElement);
#endif

  new (firstUpContainer) StenoFirstUp(*processorElement);
  new (allUpContainer) StenoAllUp(*processorElement);
  processorElement = config->useFirstUp
                         ? (StenoProcessorElement *)&firstUpContainer.value
                         : (StenoProcessorElement *)&allUpContainer.value;
  processorElement = new (triggerContainer) StenoPassthrough(processorElement);

  if (config->useRepeat) {
    processorElement = new (repeatContainer) StenoRepeat(*processorElement);
  }

  processors = processorElement;

  SplitConsole::AddConsoleCommands(console);
}

void ButtonScript::OnStenoKeyPressed() {
#if JAVELIN_USE_EMBEDDED_STENO
  processors->Process(stenoState, StenoAction::PRESS);
#endif
}

void ButtonScript::OnStenoKeyReleased() {
#if JAVELIN_USE_EMBEDDED_STENO
#if TRACE_RELEASE_PROCESSING_TIME
  uint32_t t0 = Clock::GetMicroseconds();
#endif
  processors->Process(stenoState, StenoAction::RELEASE);
#if TRACE_RELEASE_PROCESSING_TIME
  uint32_t t1 = Clock::GetMicroseconds();
  Console::Printf("Release processing time: %u\n\n", t1 - t0);
#endif
#endif
}

void ButtonScript::CancelStenoKeys(StenoKeyState state) {
#if JAVELIN_USE_EMBEDDED_STENO
  processors->Process(state, StenoAction::CANCEL_KEY);
#endif
}

void ButtonScript::CancelAllStenoKeys() {
#if JAVELIN_USE_EMBEDDED_STENO
  processors->Process(StenoKeyState(0), StenoAction::CANCEL_ALL);
#endif
}

void FlushBuffers() {
  MainReportBuilder::instance.FlushAllIfRequired();
  Console::Flush();
}

//---------------------------------------------------------------------------
