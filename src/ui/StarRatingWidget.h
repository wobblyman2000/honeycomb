#pragma once

#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QWidget>
#include <cmath>

namespace honeycomb {

// MusicBee-style 0.5 to 5.0 star rating widget (stored as 0..10 half-star units)
class StarRatingWidget : public QWidget {
    Q_OBJECT
public:
    explicit StarRatingWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setFixedSize(116, 22);
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        updateTooltip();
    }

    // rating is in half-star units: 0..10 (0 = unrated, 1 = 0.5★, ..., 10 = 5.0★)
    void setRating(int halfStars) {
        m_rating = qBound(0, halfStars, 10);
        updateTooltip();
        update();
    }

    int rating() const { return m_rating; }

signals:
    void ratingChanged(int newHalfStarRating);

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const int displayVal = (m_hoverRating >= 0) ? m_hoverRating : m_rating;
        const QColor activeCol("#f5a623");
        const QColor emptyCol("#4a4f62");

        for (int i = 0; i < 5; ++i) {
            const double cx = 11.0 + i * 22.0;
            const double cy = height() * 0.5;
            const QPolygonF star = makeStarPolygon(cx, cy, 8.5, 3.8);

            const int rem = displayVal - i * 2;
            // Draw empty star outline/fill first
            p.setPen(QPen(rem > 0 ? activeCol : emptyCol, 1.1));
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(star);

            if (rem >= 2) {
                p.setPen(Qt::NoPen);
                p.setBrush(activeCol);
                p.drawPolygon(star);
            } else if (rem == 1) {
                p.save();
                p.setClipRect(QRectF(cx - 10.0, 0.0, 10.0, height()));
                p.setPen(Qt::NoPen);
                p.setBrush(activeCol);
                p.drawPolygon(star);
                p.restore();
            }
        }
    }

    void mouseMoveEvent(QMouseEvent* ev) override {
        const int hs = halfStarAtX(ev->position().x());
        if (hs != m_hoverRating) {
            m_hoverRating = hs;
            update();
        }
    }

    void leaveEvent(QEvent*) override {
        if (m_hoverRating != -1) {
            m_hoverRating = -1;
            update();
        }
    }

    void mousePressEvent(QMouseEvent* ev) override {
        if (ev->button() != Qt::LeftButton) return;
        const int clicked = halfStarAtX(ev->position().x());
        const int next = (m_rating == clicked) ? 0 : clicked;
        setRating(next);
        emit ratingChanged(next);
    }

private:
    static int halfStarAtX(double x) {
        const int slot = static_cast<int>(x / 11.0); // each half-star is 11px wide
        return qBound(1, slot + 1, 10);
    }

    static QPolygonF makeStarPolygon(double cx, double cy, double outerR, double innerR) {
        QPolygonF poly;
        constexpr double pi = 3.14159265358979323846;
        for (int i = 0; i < 10; ++i) {
            const double r = (i % 2 == 0) ? outerR : innerR;
            const double angle = -pi / 2.0 + i * (pi / 5.0);
            poly << QPointF(cx + r * std::cos(angle), cy + r * std::sin(angle));
        }
        return poly;
    }

    void updateTooltip() {
        if (m_rating <= 0) {
            setToolTip("Unrated — click left/right half of a star for 0.5–5.0 ★");
        } else {
            setToolTip(QString("%1 / 5.0 ★ (click active star to clear)").arg(m_rating / 2.0, 0, 'f', 1));
        }
    }

    int m_rating = 0;
    int m_hoverRating = -1;
};

} // namespace honeycomb
