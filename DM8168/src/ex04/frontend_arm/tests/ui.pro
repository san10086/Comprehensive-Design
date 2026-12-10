QT += core gui testlib
greaterThan(QT_MAJOR_VERSION, 4): QT += widgets
TEMPLATE = app
SOURCES += ../app/EngineClient.cpp
SOURCES += ../app/AudioProcess.cpp
HEADERS += ../app/EngineClient.h
HEADERS += ../app/AudioProcess.h
HEADERS += ../app/UiTiming.h
TARGET = test_ui
CONFIG += console warn_on
CONFIG -= app_bundle
INCLUDEPATH += ../app ../ipc_peer
SOURCES += test_ui.cpp ../app/MainWindow.cpp ../app/RunRequest.cpp ../app/PipelineRunner.cpp ../app/IpcSession.cpp ../app/AudioBackend.cpp ../app/WavReader.cpp ../app/WaveformWidget.cpp ../app/DirectionPicker.cpp
HEADERS += ../app/MainWindow.h ../app/RunRequest.h ../app/PipelineRunner.h ../app/IpcSession.h ../app/AudioBackend.h ../app/WavReader.h ../app/WaveformWidget.h ../app/DirectionPicker.h
RESOURCES += ../app/resources.qrc
unix:!macx: LIBS += -lpthread
linux: LIBS += -ldl
greaterThan(QT_MAJOR_VERSION, 5): QT += core5compat
win32 {
    # Layout/waveform checks only. System V IPC is unavailable on Windows.
    SOURCES -= ../app/IpcSession.cpp
    SOURCES += ipc_unavailable.cpp
}

SOURCES += ../app/SpatialField.cpp ../app/ConsoleMeters.cpp
SOURCES += ../app/ParameterSlider.cpp
HEADERS += ../app/ParameterSlider.h
HEADERS += ../app/SpatialField.h ../app/ConsoleMeters.h ../app/RuntimeStatus.h
