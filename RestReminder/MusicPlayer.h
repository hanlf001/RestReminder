#pragma once

#include <QWidget>
#include <QMediaPlayer>
#include <QMediaPlaylist>

class MusicPlayer : public QWidget {
    Q_OBJECT
public:
    explicit MusicPlayer(QWidget* parent = nullptr);

    void setMusicFolder(const QString& folderPath);
    void play();
    void pauseOrResume();
    void next();
    void previous();

private:
    QMediaPlayer* player;
    QMediaPlaylist* playlist;
    bool isPaused = false;
};
