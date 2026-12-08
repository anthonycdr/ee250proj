"""
focus_logic.py
EE 250 Final Project: Phone Detector
Turns per-frame YOLO detections into a distraction level.

Processing (not a single threshold):
  1. Phone only counts if its box overlaps a person box (in hand) and its
     center is above the desk line (not lying on the desk).
  2. Sliding window over the last WINDOW frames with hysteresis:
     "held" turns on at >= 70% of frames, off at <= 30%. Kills flicker.
  3. Away detection: no person for AWAY_S seconds pauses the session.
  4. Escalation state machine on how long the phone has been held:
     < 3 s grace (checking the time is fine), 3-10 s tick, 10-20 s beeps,
     20 s+ fan.

AI acknowledgment: first draft written with help from Claude (Anthropic).
Reviewed, tested and tuned by the team.
"""
from collections import deque

WINDOW = 10          # frames in sliding window
ON_RATIO = 0.7       # held turns on
OFF_RATIO = 0.3      # held turns off
GRACE_S = 3
BUZZ_S = 10
FAN_S = 20
AWAY_S = 5
DESK_Y = 0.85        # fraction of frame height; phone center below this = on desk

STATES = ["focused", "warn", "buzz", "fan"]


def overlaps(a, b):
    """a, b = [x1, y1, x2, y2]"""
    return not (a[2] < b[0] or b[2] < a[0] or a[3] < b[1] or b[3] < a[1])


def phone_in_hand(phones, persons, frame_h):
    for p in phones:
        cy = (p[1] + p[3]) / 2
        if cy > DESK_Y * frame_h:
            continue
        if any(overlaps(p, q) for q in persons):
            return True
    return False


class Focus:
    def __init__(self):
        self.session = False
        self.reset_stats()

    def reset_stats(self):
        self.hist = deque(maxlen=WINDOW)
        self.held = False
        self.held_since = None
        self.last_person = None
        self.level = 0
        self.state = "idle"
        self.pickups = 0
        self.distracted_s = 0.0
        self.longest = 0.0
        self.events = []     # finished pickups (duration s), drained by server

    def toggle(self, now):
        self.session = not self.session
        self.reset_stats()
        self.last_person = now
        self.state = "focused" if self.session else "idle"

    def _release(self, now):
        if self.held_since is not None:
            d = now - self.held_since
            if d >= GRACE_S:
                self.pickups += 1
                self.longest = max(self.longest, d)
                self.events.append(round(d, 1))
        self.held_since = None
        self.held = False
        self.hist.clear()

    def update(self, in_hand, person, now, dt):
        if not self.session:
            self.level, self.state = 0, "idle"
            return

        if person:
            self.last_person = now
        if now - self.last_person > AWAY_S:
            self._release(now)
            self.level, self.state = 0, "away"
            return

        self.hist.append(in_hand)
        ratio = sum(self.hist) / WINDOW
        if not self.held and len(self.hist) == WINDOW and ratio >= ON_RATIO:
            self.held = True
            self.held_since = now
        elif self.held and ratio <= OFF_RATIO:
            self._release(now)

        if self.held:
            d = now - self.held_since
            if d >= GRACE_S:
                self.distracted_s += dt
            self.level = 0 if d < GRACE_S else 1 if d < BUZZ_S else 2 if d < FAN_S else 3
        else:
            self.level = 0
        self.state = STATES[self.level]
