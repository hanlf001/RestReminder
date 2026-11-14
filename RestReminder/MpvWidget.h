#ifndef MPVWIDGET_H
#define MPVWIDGET_H

#include <QOpenGLWidget>
#include <QList>
#include <QString>

struct mpv_handle;
struct mpv_render_context;

class MpvWidget : public QOpenGLWidget {
    Q_OBJECT
public:
    explicit MpvWidget(QWidget* parent = nullptr);
    ~MpvWidget() override;

    void loadFile(const QString& path);
    void play();
    void pause();
    void togglePlay();
    void stop();
    void seek(qint64 ms);
    void setVolume(int v);
    void setMute(bool m);
    void setFullScreen(bool fs);
    void setSpeed(double s);

    struct AudioTrack {
        int id = 0;
        QString lang;
        QString title;
    };
    QList<AudioTrack> audioTracks() const;
    void setAudioTrack(int id);
    int currentAudioTrack() const;

    qint64 position() const { return _position; }
    qint64 duration() const { return _duration; }
    bool isPlaying() const { return _playing; }
    QString currentFile() const { return _currentFile; }

signals:
    void positionChanged(qint64 ms);
    void durationChanged(qint64 ms);
    void endOfMedia();
    void mediaChanged();
    void errorOccurred(const QString& msg);
    void doubleClicked();
    void glReady();

protected:
    void initializeGL() override;
    void paintGL() override;
    void resizeGL(int w, int h) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private slots:
    void maybeUpdate();

private:
    static void onUpdate(void* ctx);
    void handleEvent();

    mpv_handle* _mpv = nullptr;
    mpv_render_context* _mpvGl = nullptr;
    qint64 _position = 0;
    qint64 _duration = 0;
    bool _playing = false;
    QString _currentFile;
};

#endif // MPVWIDGET_H
