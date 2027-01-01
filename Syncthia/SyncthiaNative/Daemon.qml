pragma Singleton
import QtQuick
import Audacity.ProjectScene 1.0
import Audacity.Playback 1.0
import Audacity.Record 1.0
import "." as Native

Native.ClockService {
    transport: PlaybackStateModel {}
    toolbar: PlaybackToolBarModel {}
    leadIn: LeadInRecordingIndicatorModel {}
}
