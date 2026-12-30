// Small fixed histories. Only the worker writes its audio history. The
// main thread copies it while paused and owns the display history.
#pragma once
namespace bench {
struct AudioEvent {
    unsigned at, tick, span, idle, poll, query, capture, pcm, write, blocks;
    unsigned sound, mix, snapshot, cycles, samples, detailed;
    unsigned lead, minLead, gaps, retries, deferred, cursorLate, clockLate, guardLate;
    unsigned window() const { return idle+span; }
    unsigned gameMs() const {
        return capture>=sound+snapshot ? capture-sound-snapshot : 0;
    }
    unsigned z80Ms() const { return sound>=mix ? sound-mix : 0; }
};
struct FrameEvent {
    unsigned at, tick, span, wait, lock, draw, submit, present, other;
};
template<class T> struct Events {
    enum { Capacity=16 };
    T items[Capacity];
    unsigned count, next;
    void push(const T& value) {
        items[next]=value;
        next=(next+1)%Capacity;
        if (count<Capacity) ++count;
    }
    const T& get(unsigned i) const {
        return items[(next+Capacity-count+i)%Capacity];
    }
};
struct AudioHistory {
    AudioEvent slow, incident;
    Events<AudioEvent> recent;
    unsigned events, retries, deferred;
    void add(const AudioEvent& e) {
        retries+=e.retries;
        deferred+=e.deferred;
        if (e.window()>slow.window()) slow=e;
        if (e.gaps || e.retries || e.deferred) {
            if (!events || (e.gaps && !incident.gaps) ||
                ((!!e.gaps)==(!!incident.gaps) && e.window()>incident.window()))
                incident=e;
            ++events;
            recent.push(e);
        }
    }
    const AudioEvent& focus() const { return events ? incident : slow; }
};
struct FrameHistory {
    FrameEvent slow;
    Events<FrameEvent> recent;
    // Unsigned distances also work across the millisecond clock wrap.
    // Only link windows which share at least one measured millisecond.
    const FrameEvent *overlap(const AudioEvent& a) const {
        const FrameEvent *best=0;
        if (!a.window()) return best;
        for (unsigned i=0;i<=recent.count;++i) {
            const FrameEvent& f=i==recent.count ? slow : recent.get(i);
            if (f.span && (a.at-f.at<f.span || f.at-a.at<a.window()) &&
                (!best || f.span>best->span)) best=&f;
        }
        return best;
    }
    void add(const FrameEvent& e,unsigned hz) {
        if (e.span>slow.span) slow=e;
        if (e.span>1000 || e.span*hz>1500) recent.push(e);
    }
};
}
