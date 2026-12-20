//---------------------------------------------------------------------------

#include "split_hid_report_buffer.h"
#include "console_report_buffer.h"
#include "main_report_builder.h"
#include "pico_split.h"
#include "plover_hid_report_buffer.h"
#include "usb_descriptors.h"
#include <hardware/watchdog.h>
#include <pico/time.h>
#include <string.h>

//---------------------------------------------------------------------------

#if JAVELIN_SPLIT

//---------------------------------------------------------------------------

SplitHidReportBuffer::SplitHidReportBufferData SplitHidReportBuffer::instance;

//---------------------------------------------------------------------------

static uint8_t CalculateAvailable(size_t bufferAvailable, size_t queued) {
  return bufferAvailable > queued ? bufferAvailable - queued : 0;
}

void SplitHidReportBuffer::SplitHidReportBufferSize::UpdateBuffer(
    TxBuffer &buffer) {
  HidBufferSize newBufferSize;
  newBufferSize.value = 0;
  newBufferSize.available[ITF_NUM_KEYBOARD] = CalculateAvailable(
      MainReportBuilder::instance.GetAvailableBufferCount(),
      instance.GetQueuedCount(ITF_NUM_KEYBOARD));
  newBufferSize.available[ITF_NUM_CONSOLE] = CalculateAvailable(
      ConsoleReportBuffer::instance.GetAvailableBufferCount(),
      instance.GetQueuedCount(ITF_NUM_CONSOLE));
  newBufferSize.available[ITF_NUM_PLOVER_HID] = CalculateAvailable(
      PloverHidReportBuffer::instance.GetAvailableBufferCount(),
      instance.GetQueuedCount(ITF_NUM_PLOVER_HID));

  if (!dirty && newBufferSize.value == bufferSize.value) {
    return;
  }

  if (!buffer.Add(SplitHandlerId::HID_BUFFER_SIZE, &newBufferSize,
                  sizeof(newBufferSize))) {
    return;
  }
  dirty = false;
  bufferSize = newBufferSize;
}

void SplitHidReportBuffer::SplitHidReportBufferSize::OnDataReceived(
    const void *data, size_t length) {
  if (length < sizeof(HidBufferSize)) {
    return;
  }

  const HidBufferSize received = *(const HidBufferSize *)data;
  for (size_t i = 0; i < sizeof(HidBufferSize::available); ++i) {
    bufferSize.available[i] =
        CalculateAvailable(received.available[i], instance.GetQueuedCount(i));
  }
}

//---------------------------------------------------------------------------

QueueEntry<SplitHidReportBuffer::EntryData> *
SplitHidReportBuffer::SplitHidReportBufferData::CreateEntry(uint8_t interface,
                                                            uint8_t reportId,
                                                            const uint8_t *data,
                                                            size_t length) {
  QueueEntry<EntryData> *entry = new (length) QueueEntry<EntryData>;
  entry->data.interface = interface;
  entry->data.reportId = reportId;
  entry->data.length = length;
  entry->next = nullptr;
  memcpy(entry->data.data, data, length);
  return entry;
}

//---------------------------------------------------------------------------

void SplitHidReportBuffer::SplitHidReportBufferData::Add(uint8_t interface,
                                                         uint8_t reportId,
                                                         const uint8_t *data,
                                                         size_t length) {
  while (bufferSize.bufferSize.available[interface] == 0) {
    PicoSplit::Update();
#if JAVELIN_USE_WATCHDOG
    watchdog_update();
#endif
    sleep_us(100);
  }
  bufferSize.bufferSize.available[interface]--;

  QueueEntry<EntryData> *entry = CreateEntry(interface, reportId, data, length);
  AddEntry(entry);
}

void SplitHidReportBuffer::SplitHidReportBufferData::Update() {
  while (head) {
    if (!ProcessEntry(head)) {
      return;
    }

    RemoveHead();
  }
}

bool SplitHidReportBuffer::SplitHidReportBufferData::ProcessEntry(
    const QueueEntry<EntryData> *entry) {
  switch (entry->data.interface) {
  case ITF_NUM_KEYBOARD: {
    auto &reportBuffer = MainReportBuilder::instance.reportBuffer;
    if (reportBuffer.IsFull()) {
      return false;
    }

    reportBuffer.SendReport(entry->data.reportId, entry->data.data,
                            entry->data.length);
    return true;
  }
  case ITF_NUM_CONSOLE: {
    auto &reportBuffer = ConsoleReportBuffer::instance.reportBuffer;
    if (reportBuffer.IsFull()) {
      return false;
    }

    reportBuffer.SendReport(entry->data.reportId, entry->data.data,
                            entry->data.length);
    return true;
  }
  case ITF_NUM_PLOVER_HID: {
    auto &reportBuffer = PloverHidReportBuffer::instance;
    if (reportBuffer.IsFull()) {
      return false;
    }

    reportBuffer.SendReport(entry->data.reportId, entry->data.data,
                            entry->data.length);
    return true;
  }
  }
  // If the interface is unknown, just return true to remove it from the
  // queue.
  return true;
}

//---------------------------------------------------------------------------

void SplitHidReportBuffer::SplitHidReportBufferData::UpdateBuffer(
    TxBuffer &buffer) {
  while (head) {
    if (!buffer.Add(SplitHandlerId::HID_REPORT, &head->data,
                    head->data.length + sizeof(EntryData))) {
      return;
    }

    RemoveHead();
  }
}

void SplitHidReportBuffer::SplitHidReportBufferData::OnDataReceived(
    const void *data, size_t length) {
  const EntryData *entryData = (const EntryData *)data;

  QueueEntry<EntryData> *entry =
      CreateEntry(entryData->interface, entryData->reportId, entryData->data,
                  entryData->length);
  AddEntry(entry);
  bufferSize.dirty = true;
}

//---------------------------------------------------------------------------

#endif // JAVELIN_SPLIT

//---------------------------------------------------------------------------
