//---------------------------------------------------------------------------

#include "main_task.h"
#include "javelin/button_script_manager.h"
#include "javelin/button_state.h"
#include "javelin/clock.h"
#include "javelin/console.h"
#include "javelin/flash.h"
#include "javelin/split/split_key_state.h"
#include "javelin/timer_manager.h"
#include "pico_button_state.h"
#include "pico_encoder_state.h"
#include "pinnacle.h"

//---------------------------------------------------------------------------

#if JAVELIN_SPLIT && !JAVELIN_SPLIT_IS_MASTER
JavelinStaticAllocate<SlaveTask> SlaveTask::container;
#else
JavelinStaticAllocate<MasterTask> MasterTask::container;
#endif

//---------------------------------------------------------------------------

#if JAVELIN_SPLIT
void MasterTask::UpdateBuffer(TxBuffer &buffer) {
  if (timestampState == TimestampState::REQUEST_TIMESTAMP) {
    const uint32_t now = Clock::GetMilliseconds();
    if (!buffer.Add(SplitHandlerId::KEY_STATE, &now, sizeof(uint32_t))) {
      return;
    }

    timestampState = TimestampState::WAITING_FOR_RESPONSE;
  }
}

void MasterTask::OnTransmitConnected() {
  timestampState = TimestampState::REQUEST_TIMESTAMP;
}

void MasterTask::OnReceiveConnectionReset() {
  shouldProcessQueue = true;
  timestampState = TimestampState::DISCONNECTED;
  slaveState.ClearAll();
  slaveStates.Reset();
}

void MasterTask::OnDataReceived(const void *data, size_t length) {
  shouldProcessQueue = true;

  const SplitKeyState *transmitData = (SplitKeyState *)data;
  slaveTimestamp = transmitData->GetTimestamp();

  if (transmitData->HasButtonState()) {
    if (slaveStates.IsFull()) {
      // If the slave is full, remove the oldest entry.
      slaveStates.RemoveFront();
    }

    TimedButtonState &timedButtonState = slaveStates.Add();
    timedButtonState.timestamp = slaveTimestamp;
    timedButtonState.state = transmitData->GetButtonState(length);
  }

  if (timestampState == TimestampState::WAITING_FOR_RESPONSE) {
    timestampState = TimestampState::RESPONSE_RECEIVED;
  }
}
#endif

#if JAVELIN_SPLIT
inline bool MasterTask::IsWaitingForSlaveTimestamp() const {
  switch (timestampState) {
  case TimestampState::DISCONNECTED:
  case TimestampState::INACTIVE:
    return false;

  case TimestampState::REQUEST_TIMESTAMP:
  case TimestampState::WAITING_FOR_RESPONSE:
  case TimestampState::RESPONSE_RECEIVED:
    return true;
  }
  return true;
}

inline void MasterTask::RequestSlaveTimestamp() {
  switch (timestampState) {
  case TimestampState::DISCONNECTED:
    shouldProcessQueue = true;
    break;

  case TimestampState::INACTIVE:
    timestampState = TimestampState::REQUEST_TIMESTAMP;
    break;

  case TimestampState::REQUEST_TIMESTAMP:
  case TimestampState::WAITING_FOR_RESPONSE:
  case TimestampState::RESPONSE_RECEIVED:
    break;
  }
}
#endif

inline uint32_t MasterTask::GetScriptTime() const {
#if JAVELIN_SPLIT
  if (slaveStates.IsNotEmpty()) {
    if (PicoButtonState::IsEmpty() ||
        int32_t(slaveStates.Front().timestamp -
                PicoButtonState::Front().timestamp) <= 0) {
      return slaveStates.Front().timestamp;
    } else {
      return PicoButtonState::Front().timestamp;
    }
  } else if (PicoButtonState::IsNotEmpty()) {
    return PicoButtonState::Front().timestamp;
  }
#else
  if (PicoButtonState::IsNotEmpty()) {
    return PicoButtonState::Front().timestamp;
  }
#endif
  return Clock::GetMilliseconds();
}

void MasterTask::UpdateQueue() {
  if (!PicoButtonState::HasData()) {
    return;
  }

#if JAVELIN_SPLIT
  RequestSlaveTimestamp();

  // TODO: Jan 2026, remove this. This is to show the pair firmware
  // needs updating message after switching to keypress queues.
  if (slaveTimestamp == 0) {
    shouldProcessQueue = true;
  }

#else
  shouldProcessQueue = true;
#endif
}

void MasterTask::Update() {
  if (Flash::IsUpdating()) {
    return;
  }

  UpdateQueue();
  Pinnacle::Update();
  PicoEncoderState::Update();

  if (shouldProcessQueue) {
    shouldProcessQueue = false;
    ProcessQueue();
  }

  const uint32_t scriptTime = GetScriptTime();
  ButtonScriptManager::GetInstance().Tick(scriptTime);
}

void MasterTask::ProcessQueue() {
  for (;;) {
#if JAVELIN_SPLIT
    uint32_t scriptTime;

    if (slaveStates.IsNotEmpty()) {
      if (PicoButtonState::IsEmpty() ||
          int32_t(PicoButtonState::Front().timestamp -
                  slaveStates.Front().timestamp) >= 0) {
        const TimedButtonState &front = slaveStates.RemoveFront();
        scriptTime = front.timestamp;
        slaveState = front.state;
      } else {
        const TimedButtonState &front = PicoButtonState::Front();
        scriptTime = front.timestamp;
        localState = front.state;
        PicoButtonState::RemoveFront();
      }
    } else if (PicoButtonState::IsNotEmpty()) {
      if (IsWaitingForSlaveTimestamp()) {
        const uint32_t delta =
            PicoButtonState::Front().timestamp - slaveTimestamp;
        if (0 < delta && delta < 2048) {
          break;
        }
      }
      const TimedButtonState &front = PicoButtonState::Front();
      scriptTime = front.timestamp;
      localState = front.state;
      PicoButtonState::RemoveFront();
    } else {
      break;
    }

    const ButtonState currentState = localState | slaveState;
    ButtonScriptManager::GetInstance().Update(currentState, scriptTime);
#else
    if (PicoButtonState::IsEmpty()) {
      return;
    }

    const TimedButtonState &front = PicoButtonState::Front();
    ButtonScriptManager::GetInstance().Update(front.state, front.timestamp);
    PicoButtonState::RemoveFront();
#endif
  }

#if JAVELIN_SPLIT
  switch (timestampState) {
  case TimestampState::RESPONSE_RECEIVED:
    if (PicoButtonState::IsNotEmpty()) {
      timestampState = TimestampState::REQUEST_TIMESTAMP;
    } else {
      timestampState = TimestampState::INACTIVE;
    }
    break;

  case TimestampState::INACTIVE:
    if (PicoButtonState::IsNotEmpty()) {
      timestampState = TimestampState::REQUEST_TIMESTAMP;
    }
    break;

  case TimestampState::DISCONNECTED:
  case TimestampState::REQUEST_TIMESTAMP:
  case TimestampState::WAITING_FOR_RESPONSE:
    break;
  }
#endif
}

void MasterTask::PrintInfo() const {
  Console::Printf("Master Task\n");
  Console::Printf("  Script time: %u ms\n", GetScriptTime());
  Console::Printf("  Local state queue: %zu entries\n",
                  PicoButtonState::GetCount());
#if JAVELIN_SPLIT
  Console::Printf("  Split state queue: %zu entries\n", slaveStates.GetCount());
#endif
}

//---------------------------------------------------------------------------

void SlaveTask::OnTransmitConnected() {
  updateMasterTimestampOffset = true;
  timestampOffsetIndex = 0;
  buffers.Reset();
}

void SlaveTask::OnDataReceived(const void *data, size_t length) {
  needsTransmit = true;
  const uint32_t masterTimestamp = *(uint32_t *)data;
  const uint32_t offset = masterTimestamp - Clock::GetMilliseconds();

  timestampOffsets[timestampOffsetIndex++ & (TIMESTAMP_HISTORY_COUNT - 1)] =
      offset;

  if (timestampOffsetIndex % 64 == 0) {
    // To avoid clock drift between the halves causing sync issues,
    // re-evaluate the masterTimestampOffset every 64 samples.
    masterTimestampOffset = timestampOffsets[0];
    for (size_t i = 1; i < TIMESTAMP_HISTORY_COUNT; ++i) {
      if (int32_t(timestampOffsets[i] - masterTimestampOffset) > 0) {
        masterTimestampOffset = timestampOffsets[i];
      }
    }
  } else if (updateMasterTimestampOffset) {
    masterTimestampOffset = offset;
    updateMasterTimestampOffset = false;
  } else if (int32_t(offset - masterTimestampOffset) > 0) {
    masterTimestampOffset = offset;
  }
}

void SlaveTask::Update() {
  if (Flash::IsUpdating()) {
    return;
  }

  Pinnacle::Update();
  PicoEncoderState::Update();

  ButtonScriptManager::GetInstance().Tick(Clock::GetMilliseconds());
  UpdateQueue();
}

void SlaveTask::UpdateQueue() {
  if (!PicoButtonState::HasData()) {
    return;
  }

  do {
    const TimedButtonState &buttonStateEntry = PicoButtonState::Front();

    if (buffers.IsFull()) {
      buffers.RemoveFront();
    }
    buffers.Add(buttonStateEntry);

    ButtonScriptManager::GetInstance().Update(buttonStateEntry.state,
                                              buttonStateEntry.timestamp);
    PicoButtonState::RemoveFront();
  } while (PicoButtonState::HasData());
}

void SlaveTask::UpdateBuffer(TxBuffer &buffer) {
  if (buffers.IsNotEmpty()) {
    needsTransmit = false;

    do {
      const TimedButtonState &entry = buffers.Front();

      SplitKeyState transmitData;
      const size_t dataSize = transmitData.Set(
          entry.timestamp + masterTimestampOffset, entry.state);
      if (!buffer.Add(SplitHandlerId::KEY_STATE, &transmitData, dataSize)) {
        return;
      }

      buffers.RemoveFront();
    } while ((buffers.IsNotEmpty()));
  } else if (needsTransmit) {
    SplitKeyState transmitData;
    const size_t dataSize =
        transmitData.Set(Clock::GetMilliseconds() + masterTimestampOffset);
    if (!buffer.Add(SplitHandlerId::KEY_STATE, &transmitData, dataSize)) {
      return;
    }
    needsTransmit = false;
  }
}

//---------------------------------------------------------------------------
