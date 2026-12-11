#include "Widget.h"
#include "../panel/NewUi.h"

Widget::Widget(const std::string& id)
    : id(id),
      x(0.0f),
      y(0.0f),
      w(0.0f),
      h(0.0f),
      hitX(0.0f),
      hitY(0.0f),
      hitW(0.0f),
      hitH(0.0f),
      blocked(false),
      pressStarted(false) {}

Widget& Widget::bounds(float bx, float by, float bw, float bh) {
    x = bx;
    y = by;
    w = bw;
    h = bh;
    hitX = bx;
    hitY = by;
    hitW = bw;
    hitH = bh;
    return *this;
}

Widget& Widget::hitArea(float hx, float hy, float hw, float hh) {
    hitX = hx;
    hitY = hy;
    hitW = hw;
    hitH = hh;
    return *this;
}

Widget& Widget::block(bool isBlocked) {
    blocked = isBlocked;
    return *this;
}

bool Widget::hovered() const {
    return !blocked && NewUi::hit(hitX, hitY, hitW, hitH);
}

bool Widget::clicked() {
    NewUi::ClickPhase phase = blocked ? NewUi::ClickPhase::None : NewUi::clickPhase(hitX, hitY, hitW, hitH);
    pressStarted = phase == NewUi::ClickPhase::Down;
    return phase == NewUi::ClickPhase::Up;
}

void Widget::paint() {}
