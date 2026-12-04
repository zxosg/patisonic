#ifndef PATISONIC_SHUFFLE_H
#define PATISONIC_SHUFFLE_H

class TShuffleQueue
    {
public:
    enum { KTrackLimit = 1024, KHistoryLimit = 2048 };

    TShuffleQueue() : iCount(0), iHistorySize(0), iCursor(0), iRandom(1) {}
    void Seed(unsigned seed) { iRandom = seed; }
    void Reset() { iHistorySize = 0; }

    int Step(int count, int current, int direction)
        {
        if (count < 2 || count > KTrackLimit) return current;
        Ensure(count, current);
        if (direction < 0)
            return iCursor ? iHistory[--iCursor] : current;
        if (iCursor + 1 < iHistorySize)
            return iHistory[++iCursor];

        const bool newCycle = iVisitedCount == count;
        if (newCycle) ClearCycle();
        const int candidates = count - iVisitedCount - (newCycle ? 1 : 0);
        iRandom = 1664525u * iRandom + 1013904223u;
        int choice = (iRandom >> 8) % candidates;
        for (int i = 0; i < count; ++i)
            {
            if (Visited(i) || (newCycle && i == current)) continue;
            if (choice-- == 0)
                {
                Record(i);
                return i;
                }
            }
        return current;
        }

    void Select(int count, int current, int selected)
        {
        if (count < 1 || count > KTrackLimit || current == selected) return;
        Ensure(count, current);
        if (iVisitedCount == count) ClearCycle();
        Record(selected);
        }

private:
    void ClearCycle()
        {
        for (unsigned i = 0; i < sizeof iVisited; ++i) iVisited[i] = 0;
        iVisitedCount = 0;
        }
    bool Visited(int index) const { return (iVisited[index / 8] >> (index % 8)) & 1; }
    void Ensure(int count, int current)
        {
        if (iHistorySize && iCount == count && iHistory[iCursor] == current) return;
        iCount = count;
        iHistorySize = 0;
        iCursor = -1;
        ClearCycle();
        Record(current);
        }
    void Record(int index)
        {
        if (!Visited(index))
            {
            iVisited[index / 8] |= 1 << (index % 8);
            ++iVisitedCount;
            }
        if (iCursor + 1 == KHistoryLimit)
            {
            // Keep the most recent half when the bounded history fills.
            for (int i = 0; i < KHistoryLimit / 2; ++i)
                iHistory[i] = iHistory[i + KHistoryLimit / 2];
            iCursor -= KHistoryLimit / 2;
            }
        iHistory[++iCursor] = static_cast<unsigned short>(index);
        iHistorySize = iCursor + 1;
        }

    int iCount, iHistorySize, iCursor, iVisitedCount;
    unsigned iRandom;
    unsigned char iVisited[KTrackLimit / 8];
    unsigned short iHistory[KHistoryLimit];
    };
#endif
