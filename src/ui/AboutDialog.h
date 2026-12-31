// Copyright (c) 2026 Dennis Lang

#pragma once
#include <QDialog>

class QMovie;

class AboutDialog : public QDialog {
    Q_OBJECT
public:
    explicit AboutDialog(QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent*) override;

private:
    QMovie* m_movie;
};
