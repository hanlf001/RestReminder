#include "MusicPlayer.h"
#include <QDir>
#include <QFileInfoList>
#include <QMediaContent>
#include <QUrl>

MusicPlayer::MusicPlayer(QWidget* parent)
    : QWidget(parent), player(new QMediaPlayer(this)), playlist(new QMediaPlaylist(this)) {
    player->setPlaylist(playlist);
    playlist->setPlaybackMode(QMediaPlaylist::Loop);
}

void MusicPlayer::setMusicFolder(const QString& folderPath) {
    QDir dir(folderPath);
    QStringList nameFilters = { "*.mp3", "*.wav" };
    QFileInfoList files = dir.entryInfoList(nameFilters, QDir::Files);

    playlist->clear();
    for (const QFileInfo& fileInfo : files) {
        playlist->addMedia(QUrl::fromLocalFile(fileInfo.absoluteFilePath()));
    }
    playlist->setCurrentIndex(0);
}

void MusicPlayer::play() {
    if (playlist->isEmpty()) return;
    player->play();
    isPaused = false;
}

void MusicPlayer::pauseOrResume() {
    if (isPaused) {
        player->play();
    }
    else {
        player->pause();
    }
    isPaused = !isPaused;
}

void MusicPlayer::next() {
    playlist->next();
}

void MusicPlayer::previous() {
    playlist->previous();
}

/* µ÷ÓÃ
MusicPlayer* player = new MusicPlayer(this);
player->setMusicFolder("E:/MyMusic");
player->play();

*/