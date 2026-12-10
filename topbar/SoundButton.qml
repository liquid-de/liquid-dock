// SPDX-License-Identifier: GPL-2.0-or-later
// The speaker icon (volume level or muted) and its popup: a volume slider and the output devices.
// Uses Plasma's PulseAudio/PipeWire backend.
import QtQuick
import QtQuick.Layouts
import org.kde.plasma.private.volume
import org.kde.liquidshell

BarButton {
    id: sound

    required property Item bar

    highlighted: popup.visible
    onClicked: popup.toggle()
    onWheel: wheel => {
        if (sink) {
            const step = PulseAudio.NormalVolume / 20;
            sink.volume = Math.max(0, Math.min(PulseAudio.NormalVolume, sink.volume + (wheel.angleDelta.y > 0 ? step : -step)));
            sink.muted = false;
        }
    }

    // PreferredDevice only follows the server once a model has connected to it.
    SinkModel {
        id: sinks
    }
    readonly property var sink: PreferredDevice.sink
    readonly property real level: sink ? sink.volume / PulseAudio.NormalVolume : 0
    readonly property string symbol: !sink || sink.muted || level <= 0 ? "speaker-muted"
        : level < 0.34 ? "speaker-1" : level < 0.67 ? "speaker-2" : "speaker-3"

    BarIcon {
        anchors.centerIn: parent
        name: sound.symbol
        tint: sound.bar.barColor
    }

    Popup {
        id: popup
        anchorItem: sound
        contentWidth: 300

        PopupHeader {
            text: "Sound"
            subtitle: !sound.sink ? "No output device" : sound.sink.muted ? "Muted · " + sound.sink.description
                : Math.round(sound.level * 100) + " % · " + sound.sink.description
        }
        PopupSlider {
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            Layout.topMargin: 2
            Layout.bottomMargin: 4
            symbol: sound.symbol === "speaker-muted" ? "speaker-muted" : "speaker-1"
            enabled: !!sound.sink
            // Don't fight the user's drag with updates coming back from the server.
            value: pressed ? value : (sound.sink && !sound.sink.muted ? Math.min(1, sound.level) : 0)
            onMoved: {
                sound.sink.volume = Math.round(value * PulseAudio.NormalVolume);
                sound.sink.muted = value <= 0;
            }
            onSymbolClicked: {
                if (sound.sink) {
                    sound.sink.muted = !sound.sink.muted;
                }
            }
        }

        PopupSection {
            text: "Output"
            visible: sinks.count > 0
        }
        Repeater {
            model: sinks
            delegate: PopupRow {
                required property var model
                text: model.Description
                showBadge: false
                checked: model.PulseObject.default
                onClicked: model.PulseObject.default = true
            }
        }

        PopupSeparator {}
        PopupButton {
            text: "Sound Settings…"
            onClicked: {
                popup.visible = false;
                SystemInfo.openSettings("sound");
            }
        }
    }
}
