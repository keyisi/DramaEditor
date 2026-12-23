#pragma once

#include <QObject>
#include <QStringList>
#include <memory>

class QWindow;

class ProjectPlayback final : public QObject {
    Q_OBJECT
public:
    ProjectPlayback();
    ~ProjectPlayback() override;
    QWindow* window() const;
    bool available() const;
    bool preparing() const;
    bool playing() const;
    QString status() const;
    void configure(QString worker, QStringList projectArgs, int frames);
    void toggle(int frame);
    void seek(int frame);

signals:
    void changed();
    void frameChanged(int frame);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
