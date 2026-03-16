/****************************************************************************
** Meta object code from reading C++ file 'ffrecorder.h'
**
** Created by: The Qt Meta Object Compiler version 68 (Qt 6.8.0)
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include "../../../../recorder/ffrecorder.h"
#include <QtCore/qmetatype.h>

#include <QtCore/qtmochelpers.h>

#include <memory>


#include <QtCore/qxptype_traits.h>
#if !defined(Q_MOC_OUTPUT_REVISION)
#error "The header file 'ffrecorder.h' doesn't include <QObject>."
#elif Q_MOC_OUTPUT_REVISION != 68
#error "This file was generated using the moc from 6.8.0. It"
#error "cannot be used with the include files from this version of Qt."
#error "(The moc has changed too much.)"
#endif

#ifndef Q_CONSTINIT
#define Q_CONSTINIT
#endif

QT_WARNING_PUSH
QT_WARNING_DISABLE_DEPRECATED
QT_WARNING_DISABLE_GCC("-Wuseless-cast")
namespace {

#ifdef QT_MOC_HAS_STRINGDATA
struct qt_meta_stringdata_CLASSFFRecorderENDCLASS_t {};
constexpr auto qt_meta_stringdata_CLASSFFRecorderENDCLASS = QtMocHelpers::stringData(
    "FFRecorder",
    "captureTimeTextChanged",
    "",
    "audioSamplerChanged",
    "isRecordingChanged",
    "outputPathChanged",
    "outputFileNameChanged",
    "videoResolutionChanged",
    "setVideoResolution",
    "resolution",
    "setCaptureTimeText",
    "timeText",
    "captureTimeText",
    "audioSampler",
    "isRecording",
    "outputPath",
    "outputFileName",
    "videoResolution"
);
#else  // !QT_MOC_HAS_STRINGDATA
#error "qtmochelpers.h not found or too old."
#endif // !QT_MOC_HAS_STRINGDATA
} // unnamed namespace

Q_CONSTINIT static const uint qt_meta_data_CLASSFFRecorderENDCLASS[] = {

 // content:
      12,       // revision
       0,       // classname
       0,    0, // classinfo
       8,   14, // methods
       6,   74, // properties
       0,    0, // enums/sets
       0,    0, // constructors
       0,       // flags
       6,       // signalCount

 // signals: name, argc, parameters, tag, flags, initial metatype offsets
       1,    0,   62,    2, 0x06,    7 /* Public */,
       3,    0,   63,    2, 0x06,    8 /* Public */,
       4,    0,   64,    2, 0x06,    9 /* Public */,
       5,    0,   65,    2, 0x06,   10 /* Public */,
       6,    0,   66,    2, 0x06,   11 /* Public */,
       7,    0,   67,    2, 0x06,   12 /* Public */,

 // slots: name, argc, parameters, tag, flags, initial metatype offsets
       8,    1,   68,    2, 0x0a,   13 /* Public */,
      10,    1,   71,    2, 0x0a,   15 /* Public */,

 // signals: parameters
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,
    QMetaType::Void,

 // slots: parameters
    QMetaType::Void, QMetaType::QString,    9,
    QMetaType::Void, QMetaType::QString,   11,

 // properties: name, type, flags, notifyId, revision
      12, QMetaType::QString, 0x00015001, uint(0), 0,
      13, QMetaType::QObjectStar, 0x00015001, uint(1), 0,
      14, QMetaType::Bool, 0x00015001, uint(2), 0,
      15, QMetaType::QString, 0x00015103, uint(3), 0,
      16, QMetaType::QString, 0x00015103, uint(4), 0,
      17, QMetaType::QString, 0x00015103, uint(5), 0,

       0        // eod
};

Q_CONSTINIT const QMetaObject FFRecorder::staticMetaObject = { {
    QMetaObject::SuperData::link<QObject::staticMetaObject>(),
    qt_meta_stringdata_CLASSFFRecorderENDCLASS.offsetsAndSizes,
    qt_meta_data_CLASSFFRecorderENDCLASS,
    qt_static_metacall,
    nullptr,
    qt_incomplete_metaTypeArray<qt_meta_stringdata_CLASSFFRecorderENDCLASS_t,
        // property 'captureTimeText'
        QtPrivate::TypeAndForceComplete<QString, std::true_type>,
        // property 'audioSampler'
        QtPrivate::TypeAndForceComplete<QObject*, std::true_type>,
        // property 'isRecording'
        QtPrivate::TypeAndForceComplete<bool, std::true_type>,
        // property 'outputPath'
        QtPrivate::TypeAndForceComplete<QString, std::true_type>,
        // property 'outputFileName'
        QtPrivate::TypeAndForceComplete<QString, std::true_type>,
        // property 'videoResolution'
        QtPrivate::TypeAndForceComplete<QString, std::true_type>,
        // Q_OBJECT / Q_GADGET
        QtPrivate::TypeAndForceComplete<FFRecorder, std::true_type>,
        // method 'captureTimeTextChanged'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'audioSamplerChanged'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'isRecordingChanged'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'outputPathChanged'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'outputFileNameChanged'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'videoResolutionChanged'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        // method 'setVideoResolution'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        QtPrivate::TypeAndForceComplete<const QString &, std::false_type>,
        // method 'setCaptureTimeText'
        QtPrivate::TypeAndForceComplete<void, std::false_type>,
        QtPrivate::TypeAndForceComplete<const QString &, std::false_type>
    >,
    nullptr
} };

void FFRecorder::qt_static_metacall(QObject *_o, QMetaObject::Call _c, int _id, void **_a)
{
    if (_c == QMetaObject::InvokeMetaMethod) {
        auto *_t = static_cast<FFRecorder *>(_o);
        (void)_t;
        switch (_id) {
        case 0: _t->captureTimeTextChanged(); break;
        case 1: _t->audioSamplerChanged(); break;
        case 2: _t->isRecordingChanged(); break;
        case 3: _t->outputPathChanged(); break;
        case 4: _t->outputFileNameChanged(); break;
        case 5: _t->videoResolutionChanged(); break;
        case 6: _t->setVideoResolution((*reinterpret_cast< std::add_pointer_t<QString>>(_a[1]))); break;
        case 7: _t->setCaptureTimeText((*reinterpret_cast< std::add_pointer_t<QString>>(_a[1]))); break;
        default: ;
        }
    } else if (_c == QMetaObject::IndexOfMethod) {
        int *result = reinterpret_cast<int *>(_a[0]);
        {
            using _t = void (FFRecorder::*)();
            if (_t _q_method = &FFRecorder::captureTimeTextChanged; *reinterpret_cast<_t *>(_a[1]) == _q_method) {
                *result = 0;
                return;
            }
        }
        {
            using _t = void (FFRecorder::*)();
            if (_t _q_method = &FFRecorder::audioSamplerChanged; *reinterpret_cast<_t *>(_a[1]) == _q_method) {
                *result = 1;
                return;
            }
        }
        {
            using _t = void (FFRecorder::*)();
            if (_t _q_method = &FFRecorder::isRecordingChanged; *reinterpret_cast<_t *>(_a[1]) == _q_method) {
                *result = 2;
                return;
            }
        }
        {
            using _t = void (FFRecorder::*)();
            if (_t _q_method = &FFRecorder::outputPathChanged; *reinterpret_cast<_t *>(_a[1]) == _q_method) {
                *result = 3;
                return;
            }
        }
        {
            using _t = void (FFRecorder::*)();
            if (_t _q_method = &FFRecorder::outputFileNameChanged; *reinterpret_cast<_t *>(_a[1]) == _q_method) {
                *result = 4;
                return;
            }
        }
        {
            using _t = void (FFRecorder::*)();
            if (_t _q_method = &FFRecorder::videoResolutionChanged; *reinterpret_cast<_t *>(_a[1]) == _q_method) {
                *result = 5;
                return;
            }
        }
    } else if (_c == QMetaObject::ReadProperty) {
        auto *_t = static_cast<FFRecorder *>(_o);
        (void)_t;
        void *_v = _a[0];
        switch (_id) {
        case 0: *reinterpret_cast< QString*>(_v) = _t->captureTimeText(); break;
        case 1: *reinterpret_cast< QObject**>(_v) = _t->audioSampler(); break;
        case 2: *reinterpret_cast< bool*>(_v) = _t->isRecording(); break;
        case 3: *reinterpret_cast< QString*>(_v) = _t->outputPath(); break;
        case 4: *reinterpret_cast< QString*>(_v) = _t->outputFileName(); break;
        case 5: *reinterpret_cast< QString*>(_v) = _t->videoResolution(); break;
        default: break;
        }
    } else if (_c == QMetaObject::WriteProperty) {
        auto *_t = static_cast<FFRecorder *>(_o);
        (void)_t;
        void *_v = _a[0];
        switch (_id) {
        case 3: _t->setOutputPath(*reinterpret_cast< QString*>(_v)); break;
        case 4: _t->setOutputFileName(*reinterpret_cast< QString*>(_v)); break;
        case 5: _t->setVideoResolution(*reinterpret_cast< QString*>(_v)); break;
        default: break;
        }
    } else if (_c == QMetaObject::ResetProperty) {
    } else if (_c == QMetaObject::BindableProperty) {
    }
}

const QMetaObject *FFRecorder::metaObject() const
{
    return QObject::d_ptr->metaObject ? QObject::d_ptr->dynamicMetaObject() : &staticMetaObject;
}

void *FFRecorder::qt_metacast(const char *_clname)
{
    if (!_clname) return nullptr;
    if (!strcmp(_clname, qt_meta_stringdata_CLASSFFRecorderENDCLASS.stringdata0))
        return static_cast<void*>(this);
    return QObject::qt_metacast(_clname);
}

int FFRecorder::qt_metacall(QMetaObject::Call _c, int _id, void **_a)
{
    _id = QObject::qt_metacall(_c, _id, _a);
    if (_id < 0)
        return _id;
    if (_c == QMetaObject::InvokeMetaMethod) {
        if (_id < 8)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 8;
    } else if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        if (_id < 8)
            *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType();
        _id -= 8;
    }else if (_c == QMetaObject::ReadProperty || _c == QMetaObject::WriteProperty
            || _c == QMetaObject::ResetProperty || _c == QMetaObject::BindableProperty
            || _c == QMetaObject::RegisterPropertyMetaType) {
        qt_static_metacall(this, _c, _id, _a);
        _id -= 6;
    }
    return _id;
}

// SIGNAL 0
void FFRecorder::captureTimeTextChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 0, nullptr);
}

// SIGNAL 1
void FFRecorder::audioSamplerChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 1, nullptr);
}

// SIGNAL 2
void FFRecorder::isRecordingChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 2, nullptr);
}

// SIGNAL 3
void FFRecorder::outputPathChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 3, nullptr);
}

// SIGNAL 4
void FFRecorder::outputFileNameChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 4, nullptr);
}

// SIGNAL 5
void FFRecorder::videoResolutionChanged()
{
    QMetaObject::activate(this, &staticMetaObject, 5, nullptr);
}
QT_WARNING_POP
