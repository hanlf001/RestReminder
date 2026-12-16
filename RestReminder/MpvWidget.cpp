#include "MpvWidget.h"
#include <QOpenGLContext>
#include <QOpenGLFunctions>
#include <QMouseEvent>
#include <QApplication>

#include <mpv/client.h>
#include <mpv/render.h>
#include <mpv/render_gl.h>
#include <cstring>

namespace {
void* mpvGetProcAddress(void* /*ctx*/, const char* name) {
    QOpenGLContext* ctx = QOpenGLContext::currentContext();
    if (!ctx) return nullptr;
    return reinterpret_cast<void*>(ctx->getProcAddress(name));
}
} // namespace

MpvWidget::MpvWidget(QWidget* parent)
    : QOpenGLWidget(parent) {
    _mpv = mpv_create();
    if (!_mpv) return;

    mpv_set_option_string(_mpv, "vo", "libmpv");
    mpv_set_option_string(_mpv, "hwdec", "auto-safe");
    mpv_set_option_string(_mpv, "audio-display", "no");
    mpv_set_option_string(_mpv, "cache", "yes");
    mpv_set_option_string(_mpv, "demuxer-max-bytes", "128MiB");
    if (mpv_initialize(_mpv) < 0) {
        mpv_destroy(_mpv);
        _mpv = nullptr;
        return;
    }

    mpv_request_log_messages(_mpv, "error");
    mpv_observe_property(_mpv, 0, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(_mpv, 1, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(_mpv, 2, "pause", MPV_FORMAT_FLAG);
    mpv_observe_property(_mpv, 3, "path", MPV_FORMAT_STRING);
}

MpvWidget::~MpvWidget() {
    if (_mpvGl) {
        makeCurrent();
        mpv_render_context_free(_mpvGl);
        _mpvGl = nullptr;
    }
    if (_mpv) {
        mpv_terminate_destroy(_mpv);
        _mpv = nullptr;
    }
}

void MpvWidget::initializeGL() {
    if (!_mpv) return;
    makeCurrent();

    mpv_opengl_init_params glParams;
    glParams.get_proc_address = mpvGetProcAddress;
    glParams.get_proc_address_ctx = nullptr;
    int advanced = 1;
    mpv_render_param params[] = {
        { MPV_RENDER_PARAM_API_TYPE, (void*)MPV_RENDER_API_TYPE_OPENGL },
        { MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &glParams },
        { MPV_RENDER_PARAM_ADVANCED_CONTROL, &advanced },
        { MPV_RENDER_PARAM_INVALID, nullptr }
    };
    int rc = mpv_render_context_create(&_mpvGl, _mpv, params);
    if (rc < 0) {
        _mpvGl = nullptr;
        return;
    }
    mpv_render_context_set_update_callback(_mpvGl, &MpvWidget::onUpdate, this);
    emit glReady();  // 渲染上下文已就绪，可以安全加载视频了
}

void MpvWidget::paintGL() {
    if (!_mpvGl) {
        QOpenGLFunctions* f = QOpenGLContext::currentContext()->functions();
        f->glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        f->glClear(GL_COLOR_BUFFER_BIT);
        return;
    }
    handleEvent();

    // 帧缓冲尺寸 = 逻辑尺寸 × 显示缩放（devicePixelRatioF 会返回 1.5 这种小数，
    // 老代码用的 devicePixelRatio() 只给整数部分 1，mpv 便按逻辑尺寸渲染，
    // 画面只画在左下角一块）
    const qreal dpr = devicePixelRatioF();
    int w = qRound(width() * dpr);
    int h = qRound(height() * dpr);
    mpv_opengl_fbo fbo;
    fbo.fbo = defaultFramebufferObject();
    fbo.w = w;
    fbo.h = h;
    fbo.internal_format = 0;
    int flip = 1;
    mpv_render_param params[] = {
        { MPV_RENDER_PARAM_OPENGL_FBO, &fbo },
        { MPV_RENDER_PARAM_FLIP_Y, &flip },
        { MPV_RENDER_PARAM_INVALID, nullptr }
    };
    mpv_render_context_render(_mpvGl, params);
}

void MpvWidget::resizeGL(int w, int h) {
    QOpenGLWidget::resizeGL(w, h);
}

void MpvWidget::maybeUpdate() {
    update();
}

void MpvWidget::onUpdate(void* ctx) {
    MpvWidget* self = static_cast<MpvWidget*>(ctx);
    QMetaObject::invokeMethod(self, "maybeUpdate", Qt::QueuedConnection);
}

void MpvWidget::handleEvent() {
    while (_mpv) {
        mpv_event* ev = mpv_wait_event(_mpv, 0);
        if (ev->event_id == MPV_EVENT_NONE) break;
        switch (ev->event_id) {
        case MPV_EVENT_PROPERTY_CHANGE: {
            mpv_event_property* prop = static_cast<mpv_event_property*>(ev->data);
            if (prop->name && qstrcmp(prop->name, "time-pos") == 0) {
                if (prop->format == MPV_FORMAT_DOUBLE) {
                    double* v = static_cast<double*>(prop->data);
                    _position = v ? (qint64)(*v * 1000.0) : 0;
                    emit positionChanged(_position);
                }
            }
            else if (prop->name && qstrcmp(prop->name, "duration") == 0) {
                if (prop->format == MPV_FORMAT_DOUBLE) {
                    double* v = static_cast<double*>(prop->data);
                    _duration = v ? (qint64)(*v * 1000.0) : 0;
                    emit durationChanged(_duration);
                }
            }
            else if (prop->name && qstrcmp(prop->name, "pause") == 0) {
                if (prop->format == MPV_FORMAT_FLAG) {
                    int* v = static_cast<int*>(prop->data);
                    _playing = v ? (*v == 0) : false;
                }
            }
            else if (prop->name && qstrcmp(prop->name, "path") == 0) {
                if (prop->format == MPV_FORMAT_STRING) {
                    char** v = static_cast<char**>(prop->data);
                    QString p = (v && *v) ? QString::fromUtf8(*v) : QString();
                    _currentFile = p;
                    emit mediaChanged();
                }
            }
            break;
        }
        case MPV_EVENT_END_FILE: {
            mpv_event_end_file* e = static_cast<mpv_event_end_file*>(ev->data);
            if (e->reason == MPV_END_FILE_REASON_EOF) {
                emit endOfMedia();
            }
            else if (e->reason == MPV_END_FILE_REASON_ERROR) {
                emit errorOccurred(QString::fromUtf8(mpv_error_string(e->error)));
            }
            break;
        }
        case MPV_EVENT_LOG_MESSAGE: {
            mpv_event_log_message* m = static_cast<mpv_event_log_message*>(ev->data);
            if (m && m->level && qstrcmp(m->level, "error") == 0 && m->text) {
                emit errorOccurred(QString::fromUtf8(m->text).trimmed());
            }
            break;
        }
        default:
            break;
        }
    }
}

void MpvWidget::loadFile(const QString& path) {
    if (!_mpv) return;
    QByteArray utf = path.toUtf8();
    const char* cmd[] = { "loadfile", utf.constData(), nullptr };
    mpv_command(_mpv, cmd);
    _currentFile = path;
    emit mediaChanged();
}

void MpvWidget::play() {
    if (!_mpv) return;
    int flag = 0;
    mpv_set_property(_mpv, "pause", MPV_FORMAT_FLAG, &flag);
}

void MpvWidget::pause() {
    if (!_mpv) return;
    int flag = 1;
    mpv_set_property(_mpv, "pause", MPV_FORMAT_FLAG, &flag);
}

void MpvWidget::togglePlay() {
    if (!_mpv) return;
    if (_playing) pause(); else play();
}

void MpvWidget::stop() {
    if (!_mpv) return;
    const char* cmd[] = { "stop", nullptr };
    mpv_command(_mpv, cmd);
    _position = 0;
    _duration = 0;
    _playing = false;
    emit positionChanged(0);
    emit durationChanged(0);
}

void MpvWidget::seek(qint64 ms) {
    if (!_mpv) return;
    double sec = ms / 1000.0;
    mpv_set_property(_mpv, "time-pos", MPV_FORMAT_DOUBLE, &sec);
}

void MpvWidget::setVolume(int v) {
    if (!_mpv) return;
    int64_t vol = v;
    mpv_set_property(_mpv, "volume", MPV_FORMAT_INT64, &vol);
}

void MpvWidget::setMute(bool m) {
    if (!_mpv) return;
    int flag = m ? 1 : 0;
    mpv_set_property(_mpv, "mute", MPV_FORMAT_FLAG, &flag);
}

void MpvWidget::setFullScreen(bool fs) {
    if (fs) showFullScreen();
    else showNormal();
}

void MpvWidget::setSpeed(double s) {
    if (!_mpv) return;
    if (s <= 0) s = 1.0;
    mpv_set_property(_mpv, "speed", MPV_FORMAT_DOUBLE, &s);
}

QList<MpvWidget::AudioTrack> MpvWidget::audioTracks() const {
    QList<AudioTrack> out;
    if (!_mpv) return out;
    mpv_node node;
    if (mpv_get_property(_mpv, "track-list", MPV_FORMAT_NODE, &node) < 0)
        return out;
    if (node.format == MPV_FORMAT_NODE_ARRAY) {
        for (int i = 0; i < node.u.list->num; ++i) {
            mpv_node* item = &node.u.list->values[i];
            if (item->format != MPV_FORMAT_NODE_MAP) continue;
            mpv_node_list* map = item->u.list;
            AudioTrack t;
            bool isAudio = false;
            bool isOther = false;
            for (int j = 0; j < map->num; ++j) {
                const char* key = map->keys[j];
                mpv_node* val = &map->values[j];
                if (std::strcmp(key, "type") == 0 && val->format == MPV_FORMAT_STRING) {
                    if (std::strcmp(val->u.string, "audio") == 0) isAudio = true;
                    else isOther = true;
                }
                else if (std::strcmp(key, "id") == 0 && val->format == MPV_FORMAT_INT64) {
                    t.id = static_cast<int>(val->u.int64);
                }
                else if (std::strcmp(key, "lang") == 0 && val->format == MPV_FORMAT_STRING) {
                    t.lang = QString::fromUtf8(val->u.string);
                }
                else if (std::strcmp(key, "title") == 0 && val->format == MPV_FORMAT_STRING) {
                    t.title = QString::fromUtf8(val->u.string);
                }
            }
            if (isAudio && !isOther && t.id > 0) out.append(t);
        }
    }
    mpv_free_node_contents(&node);
    return out;
}

void MpvWidget::setAudioTrack(int id) {
    if (!_mpv) return;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d", id);
    mpv_set_property_string(_mpv, "aid", buf);
}

int MpvWidget::currentAudioTrack() const {
    if (!_mpv) return -1;
    int64_t aid = -1;
    if (mpv_get_property(_mpv, "aid", MPV_FORMAT_INT64, &aid) < 0)
        return -1;
    return static_cast<int>(aid);
}

void MpvWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    emit doubleClicked();
    event->accept();
}
