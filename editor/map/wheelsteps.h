#ifndef WHEELSTEPS_H
#define WHEELSTEPS_H

#include <QWheelEvent>

/**
 * Counts whole wheel notches. Precision touchpads report a notch as many small movements,
 * so the unused part of a notch is kept until the next event or until the direction changes.
 */
class WheelSteps
{
public:
    int take(const QWheelEvent &event)
    {
        const int delta = event.angleDelta().y();
        if (delta == 0) return 0;
        if ((delta > 0) != (m_remainder > 0)) m_remainder = 0;
        m_remainder += delta;
        const int steps = m_remainder / QWheelEvent::DefaultDeltasPerStep;
        m_remainder %= QWheelEvent::DefaultDeltasPerStep;
        return steps;
    }

private:
    int m_remainder = 0;
};

#endif
