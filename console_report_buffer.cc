//---------------------------------------------------------------------------

#include "console_report_buffer.h"
#include "usb_descriptors.h"

#include <string.h>

//---------------------------------------------------------------------------

ConsoleReportBuffer ConsoleReportBuffer::instance;

//---------------------------------------------------------------------------

ConsoleReportBuffer::ConsoleReportBuffer() : reportBuffer(ITF_NUM_CONSOLE) {}

void ConsoleReportBuffer::SendData(const uint8_t *data, size_t length) {
  // Fill up the previous buffer if it's not empty.
  if (bufferSize != 0) {
    const int remaining = MAX_BUFFER_SIZE - bufferSize;
    const int bytesToAdd = length > remaining ? remaining : length;
    memcpy(buffer + bufferSize, data, bytesToAdd);
    bufferSize += bytesToAdd;

    data += bytesToAdd;
    length -= bytesToAdd;

    if (bufferSize == MAX_BUFFER_SIZE) {
      // Copy to a local buffer and reset bufferSize before SendReport to
      // prevent reentrant writes from corrupting or duplicating the packet.
      uint8_t report[MAX_BUFFER_SIZE];
      memcpy(report, buffer, MAX_BUFFER_SIZE);
      bufferSize = 0;
      reportBuffer.SendReport(0, report, MAX_BUFFER_SIZE);
    }

    if (length == 0) {
      return;
    }
  }

  // Send all full length requests.
  while (length >= MAX_BUFFER_SIZE) {
    reportBuffer.SendReport(0, data, MAX_BUFFER_SIZE);
    data += MAX_BUFFER_SIZE;
    length -= MAX_BUFFER_SIZE;
  }

  if (length > 0) {
    memcpy(buffer, data, length);
    bufferSize = length;
  }
}

//---------------------------------------------------------------------------

void ConsoleReportBuffer::Flush() {
  if (bufferSize > 0) {
    // Copy to a local buffer and reset bufferSize before SendReport to
    // prevent reentrant writes from corrupting or duplicating the packet.
    uint8_t report[MAX_BUFFER_SIZE];
    memcpy(report, buffer, bufferSize);
    memset(report + bufferSize, 0, MAX_BUFFER_SIZE - bufferSize);
    bufferSize = 0;
    reportBuffer.SendReport(0, report, MAX_BUFFER_SIZE);
  }
}

//---------------------------------------------------------------------------
