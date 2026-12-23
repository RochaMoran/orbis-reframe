#pragma once

#include <QElapsedTimer>
#include <QString>
#include <QTimer>
#include <QWidget>

// Create video's look at how its titles will come on: the title in the
// chosen design (montage::Options::design), playing over and over on a
// made-up road.
class DesignPreview : public QWidget {
    Q_OBJECT

public:
    explicit DesignPreview(QWidget *parent = nullptr);

    // `design`: a title::designId, montage::kPlainDesign or a montage::Cutout's.
    void setTitle(const QString &design, const QString &text);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;

private:
    QString m_design;
    QString m_text;
    QTimer m_timer;
    QElapsedTimer m_clock;
};
