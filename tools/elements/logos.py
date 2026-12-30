"""The title logos of New Super Mario Bros. Wii, U and U Deluxe without what the DS game isn't called: "Wii", "U" or "U Deluxe".

Each game has its logo as one picture: a star with "New", white letters on a dark plate, and the plate's sides going back to the lower right. The
letters after the period are taken away, and what they hid is drawn again: the plate beside the period and the sides behind it and behind the S.
Deluxe's lower line hides the lower sides of all letters. How light a side is depends on which way it faces and how far back it is (SIDES), which
is the same in both of the newer logos; the Wii game's is flat.
"""
import numpy as np
from PIL import Image

import crisp

K = 3                                               # new pixels to one of the game's
# How light the sides are (0 to 255): facing right, then every 15 degrees until down; from the front to the back.
SIDES = np.array([[68, 69, 71, 73, 79, 85, 90, 96, 100, 103], [73, 74, 76, 78, 83, 89, 97, 103, 109, 112], [87, 86, 87, 89, 94, 100, 106, 114, 120, 123],
                  [99, 99, 100, 101, 104, 109, 115, 122, 128, 131], [76, 76, 77, 79, 83, 88, 95, 102, 108, 111], [54, 54, 55, 57, 60, 64, 69, 74, 79, 82],
                  [41, 40, 41, 42, 43, 45, 48, 51, 54, 54]], np.float32)
# The plate around a letter, from the letter to the plate's edge: above it, to its right, below it.
PLATE = np.array([[38, 40, 56, 50, 53, 53, 53, 55, 73, 110, 122, 100], [31, 31, 42, 46, 48, 49, 53, 66, 88, 109, 94, 67],
                  [18, 18, 33, 34, 38, 41, 43, 45, 47, 43, 20, 12]], np.float32)
GRAY = np.array([.3, .59, .11], np.float32)


def parts(m):
    """The connected parts of a mask, large ones first: (left, right, top, bottom, the part's own mask from there)."""
    h, w = m.shape
    names, parent, before = np.zeros((h, w), int), [0], []

    def first(x):
        while parent[x] != x:
            x = parent[x]
        return x
    for y in range(h):
        step = np.diff(np.pad(m[y].astype(np.int8), 1))
        now = []
        for a, b in zip(np.nonzero(step == 1)[0], np.nonzero(step == -1)[0]):
            name = 0
            for pa, pb, other in before:
                if pa < b and a < pb:
                    other = first(other)
                    if not name:
                        name = other
                    elif other != name:
                        parent[other] = name
            if not name:
                name = len(parent)
                parent.append(name)
            now.append((a, b, name))
            names[y, a:b] = name
        before = now
    names = np.array([first(i) for i in range(len(parent))])[names]
    out = []
    for i in np.unique(names)[1:]:
        ys, xs = np.nonzero(names == i)
        if len(ys) > 60:
            x0, x1, y0, y1 = xs.min(), xs.max() + 1, ys.min(), ys.max() + 1
            out.append((x0, x1, y0, y1, names[y0:y1, x0:x1] == i))
    return sorted(out, key=lambda p: -p[4].sum())


def moved(a, n):
    """n pixels to the lower right."""
    out = np.zeros_like(a)
    out[n:, n:] = a[:a.shape[0] - n, :a.shape[1] - n]
    return out


def behind(front, depth):
    """How far behind the front each pixel is: 0 in front, more than depth where nothing is."""
    out = np.where(front, 0, depth + 1).astype(np.int32)
    for d in range(1, depth + 1):
        out[(out > depth) & moved(front, d)] = d
    return out


def away(m, most):
    """How far each pixel is from a shape, up to most."""
    n = int(most) + 1
    h, w = m.shape
    x = np.arange(w)
    last = np.maximum.accumulate(np.where(m, x, -4 * n), 1)
    first = np.minimum.accumulate(np.where(m, x, w + 4 * n)[:, ::-1], 1)[:, ::-1]
    row = np.minimum(np.minimum(x - last, first - x), 2 * n).astype(np.float32) ** 2
    out = row.copy()
    for d in range(1, n + 1):
        np.minimum(out[d:], row[:h - d] + d * d, out=out[d:])
        np.minimum(out[:h - d], row[d:] + d * d, out=out[:h - d])
    return np.sqrt(out)


def filled(m, n):
    """A shape without the notches of its lower edge that are narrower than n pixels."""
    h, w = m.shape
    x = np.arange(w)
    last = np.maximum.accumulate(np.where(m, x, -n - 1), 1)
    first = np.minimum.accumulate(np.where(m, x, w + n)[:, ::-1], 1)[:, ::-1]
    return m | (first - last <= n)


def soft(a, n):
    for _ in range(n):
        for axis in (0, 1):
            a = (np.roll(a, 1, axis) + 2 * a + np.roll(a, -1, axis)) / 4
    return a


def fitted(points, seen):
    """The DS's star (its corners in order) where this one is, by the corners of it that can be seen: the same star, larger and turned a little."""
    seen = seen[np.isfinite(seen).all(1)]
    size = np.ptp(seen[:, 0]) / np.ptp(points[:, 0])
    at = (points - points.min(0)) * size + seen.min(0)
    for near in (.12, .12, .1, .08, .06, .05, .04, .03, .03, .03):
        far = np.linalg.norm(at[:, None] - seen[None], axis=-1)
        ok = far.min(1) < near * np.ptp(seen[:, 0])
        if ok.sum() < 12:
            raise ValueError('its star is another one')
        m = np.linalg.lstsq(np.c_[points[ok], np.ones(ok.sum())], seen[far.argmin(1)[ok]], rcond=None)[0]
        at = np.c_[points, np.ones(len(points))] @ m
    print('logo: %d of the star\'s %d corners seen, off by %.2f pixels' % (ok.sum(), len(points), far.min(1)[ok].mean() / K))
    return at


def sides(points):
    """The lines between a shape's corners, as title.around has them."""
    after = np.roll(points, -1, 0)
    way = after - points
    return [((p + q) / 2, u / np.hypot(*u)) for p, q, u in zip(points, after, way)]


class Logo:
    """a: the game's picture, RGBA; points: the corners of the DS's star. What comes out is K times as large, 0 to 1, its colors weighed by how much shows:
    whole; upper, lower: how much of each pixel "SUPER" and "MARIO BROS." cover; lines: the two with their plates; new, room: the star alone, in a
    picture larger by room on each side."""

    def __init__(self, a, points):
        import title
        a = np.asarray(a, np.float32) / 255
        h, w = a.shape[:2]
        light = a[..., :3].min(-1) * a[..., 3]
        # Its letters: nine as high as each other and a period below, five above them, a star.
        found = parts(light > .72)
        lows = [p for p in found if p[2] > h * .25 and .02 * w < p[1] - p[0] < .12 * w and p[3] - p[2] > .15 * h]
        top, end = (int(np.median([p[i] for p in lows])) for i in (2, 3))
        high = end - top
        row = sorted(p for p in found if abs(p[2] - top) < high * .06 and abs(p[3] - end) < high * .06 or
                     abs(p[3] - end) < high * .06 and p[1] - p[0] < high * .25 and p[3] - p[2] < high * .25)
        dots = [i for i, p in enumerate(row) if p[3] - p[2] < high * .25]
        if not dots or dots[0] != 9:
            raise ValueError('its letters are not those of the title')
        low = row[:10]
        dot = low[9]
        upper = sorted(p for p in found if p[3] < top and p[0] > low[2][1] and p[3] - p[2] > high * .35 and p[1] - p[0] < .12 * w)[-5:]
        if len(upper) != 5 or upper[-1][0] > dot[1]:
            raise ValueError('its upper letters are not those of the title')
        up, down = max(p[3] for p in upper), min(p[2] for p in upper)
        upper += [p for p in found if p[0] > upper[0][0] and p[1] <= upper[-1][1] and p[2] > down and p[3] < up and p not in upper]     # (the E's bar)
        right = max(p[1] for p in upper)

        def cover(which):
            m = np.zeros((h, w), np.float32)
            for x0, x1, y0, y1, own in which:
                m[y0:y1, x0:x1][own] = 1
            near = m.copy()
            for y in (-1, 0, 1):
                for x in (-1, 0, 1):
                    near = np.maximum(near, np.roll(m, (y, x), (0, 1)))
            return near * np.clip(light / .9, 0, 1)
        small = cover(upper), cover(low)
        # The plate around the letters: its width and depth, by the end of the upper line.
        larger = lambda m: np.clip(crisp.channel(m * 255, K, .6) / 255, 0, 1)
        shown = larger(small[1])                                # (as the star leaves it)
        x0, x1 = low[1][:2]                                     # (the A, into which the star reaches in the Wii game: the same on both sides)
        letter = small[1][top - 2:end + 2, x0:x1]
        small[1][top - 2:end + 2, x0:x1] = np.maximum(letter, letter[:, ::-1])
        self.upper, self.lower = (larger(m) for m in small)
        far = [away(m > .5, high * .15 * K) for m in (self.upper, self.lower)]

        def plate(i, wide):
            square = title.corners(small[i], round(wide), round(wide)) > .5
            return np.maximum(np.clip(wide * K + .5 - far[i], 0, 1), square.repeat(K, 0).repeat(K, 1))
        part = np.s_[max(down - high // 5, 0):up, max((upper[0][0] + right) // 2 - high // 2, 0):right + high // 2]
        best = None
        for wide in np.arange(.05, .13, .004) * high:
            back = behind(plate(0, wide)[K // 2::K, K // 2::K][part] > .5, int(high * .35))[:, high // 2:]
            for depth in range(int(high * .12), int(high * .35)):
                off = np.abs((back <= depth) - a[part][:, high // 2:, 3]).sum()
                if best is None or off < best[0]:
                    best = off, wide, depth
        off, wide, depth = best
        print('logo: letters %d pixels high, a plate of %.1f around them, %d deep, off by %.4f' % (high, wide, depth, off / np.prod(a[part].shape[:2])))
        if off > .05 * np.prod(a[part].shape[:2]):
            raise ValueError('its plate is not as expected')

        # All of it larger: sharp where two colors meet, smooth elsewhere.
        weighed = np.dstack([a[..., :3] * a[..., 3:], a[..., 3:]]) * 255
        big = np.dstack([np.asarray(Image.fromarray(weighed[..., c]).resize((w * K, h * K), Image.LANCZOS)) for c in range(4)])
        sharp = np.dstack([crisp.channel(weighed[..., c], K, .6) for c in range(4)])
        steep = np.stack([np.abs(np.roll(weighed, (y, x), (0, 1)) - weighed).max(-1) for y, x in ((0, 1), (1, 0), (0, -1), (-1, 0))]).max(0)
        steep = np.asarray(Image.fromarray(np.clip((steep - 40) / 60, 0, 1).astype(np.float32)).resize((w * K, h * K), Image.BILINEAR))[..., None]
        big = np.clip(big * (1 - steep) + sharp * steep, 0, 255) / 255
        del sharp, steep                                        # (each takes up to 200 MB: what is done with goes at once, here and below)
        r, deep = wide * K, depth * K
        rest = cover([p for p in found if p[0] >= dot[1] and p[3] > top + high * .1])
        after = (behind(away(rest > .5, wide * 1.3) <= wide * 1.2, depth) <= depth).repeat(K, 0).repeat(K, 1)     # (what the other letters hid)
        plates = [plate(i, wide) for i in (0, 1)]
        plates = [np.maximum(p, filled(p > .5, round(r))) for p in plates]
        front = np.maximum(*plates)
        inside = front > .5
        back = behind(inside, deep)
        y, x = np.mgrid[:h * K, :w * K]
        side = (back > 0) & (back <= deep)
        # Which way each side faces: the edge's where it starts.
        g = soft(front.reshape(h, K, w, K).mean((1, 3)), 5)
        g = np.asarray(Image.fromarray(g).resize((w * K, h * K), Image.BICUBIC))
        gy, gx = (np.roll(g, 1, i) - np.roll(g, -1, i) for i in (0, 1))
        sy, sx = np.maximum(y - back, 0), np.maximum(x - back, 0)
        faces = np.degrees(np.arctan2(gy[sy, sx], gx[sy, sx]))
        del g, gy, gx, sy, sx
        shade = self.shade(faces, back / deep)

        # The game's own sides, where nothing hides them, say what color they are.
        own = side & (big[..., 3] > .98) & (x > upper[2][0] * K) & (y < up * K) & (back > 4 * K) & (faces > -20)
        color = np.median(big[own][:, :3], 0)
        flat = color @ GRAY < .12
        tint = color / max(color @ GRAY, 1e-3) * np.clip(np.median(big[own][:, :3] @ GRAY / shade[own]), .8, 1.25)
        drawn = np.repeat(color[None, None], h * K, 0).repeat(w * K, 1) if flat else shade[..., None] * tint
        del own, shade, faces
        # The plate beside the period: by how far from it, and whether that is above it, to its right or below.
        x1, y0, y1 = dot[1] * K, dot[2] * K, dot[3] * K
        over = np.stack([y0 - y, x + 1 - x1, y + 1 - y1]).astype(np.float32)
        which, far = over.argmax(0), np.clip(over.max(0) / r, 0, 1) * (PLATE.shape[1] - 1)
        at = np.clip(far.astype(int), 0, PLATE.shape[1] - 2)
        edge = PLATE[which, at] * (1 - far + at) + PLATE[which, at + 1] * (far - at)
        edge = np.repeat(color[None, None], h * K, 0).repeat(w * K, 1) if flat else edge[..., None] / 255 * tint
        del over, which, far, at

        # What is drawn again: beside the period and the S, and below, where another line is.
        beyond = x > (low[8][1] + wide * .5) * K
        beyond &= (y > (top - wide - 2) * K) & (after | (y < (dot[2] - wide) * K))
        lines = (big[..., 3] > .5) & (y > (end + wide + depth * 1.25) * K)
        if lines.sum() > .02 * lines.size:
            beyond |= y > (end + wide * .75) * K
        show = np.maximum(front, soft((back <= deep).astype(np.float32), 2))
        keep = big[..., :3] / np.maximum(big[..., 3:], 1e-3)
        new = np.where((inside & (x >= x1 + 1))[..., None], edge, np.where((side & ~inside)[..., None], drawn, keep))
        del edge, drawn, side
        much = soft(beyond.astype(np.float32), 3)[..., None]
        letters = np.maximum(self.upper, shown)[..., None]
        much = much * (1 - letters)
        paint = keep * (1 - much) + new * much
        del keep, new
        alpha = big[..., 3] * (1 - much[..., 0]) + np.maximum(show, letters[..., 0]) * much[..., 0]
        alpha[beyond & (back > deep)] = np.minimum(alpha, show)[beyond & (back > deep)]
        alpha[:, round((dot[1] + wide + depth + 1) * K):] = 0
        alpha[round((end + wide + depth + high * .03) * K):] = 0
        self.whole = np.dstack([paint * alpha[..., None], alpha])
        ys, xs = np.nonzero(alpha > .5)
        self.box = xs.min(), ys.min(), xs.max() + 1, ys.max() + 1
        del ys, xs, alpha, show, much, letters, beyond, lines, after, back, inside, front, shown, rest, x, y

        self.flat = flat
        self.star(title, big, found, low, upper, plates, points, r)
        del big
        # Each line with its plate alone.
        self.lines = []
        for m, p in zip((self.upper, self.lower), plates):
            c = color * (1 - m[..., None]) + m[..., None] if flat else paint
            if not flat:                                        # (bits of the star along the plate's edge)
                other = ((c.max(-1) - c.min(-1) > .22) | (c.min(-1) > .68)) & (away(m > .02, 6) > 5) & (p > .02)
                other = soft((away(other, 6) < 5).astype(np.float32), 2)[..., None]
                c = c * (1 - other) + np.median(c[(p > .9) & (m < .01)][::50], 0) * other
            self.lines.append(np.dstack([c * p[..., None], p]).astype(np.float32))

    @staticmethod
    def shade(faces, back):
        """SIDES between its numbers, 0 to 1."""
        a, b = np.clip(faces / 15, 0, 6), np.clip(back * 9, 0, 9)
        i, j = np.minimum(a.astype(int), 5), np.minimum(b.astype(int), 8)
        a, b = a - i, b - j
        s = SIDES / 255
        return ((s[i, j] * (1 - b) + s[i, j + 1] * b) * (1 - a) + (s[i + 1, j] * (1 - b) + s[i + 1, j + 1] * b) * a).astype(np.float32)

    def star(self, title, big, found, low, upper, plates, points, r):
        """The star alone with all its points, also those that the lower line hides, in a picture larger by room on each side."""
        top, left = min(p[2] for p in low[:9]) * K, upper[0][0] * K
        # Its rim is the white line that goes all around it.
        rim = max((p for p in found if p[2] * K < top - 2 * r and p[1] * K < left + r and p[3] - p[2] > .5 * (top / K - p[2])), key=lambda p: p[1] - p[0])
        x0, x1, y0, y1 = (v * K for v in rim[:4])
        room = self.room = round(3 * r)
        y1 = max(y1, top) + room                                # (as far as the hidden points may reach)
        box = np.s_[y0:y1 + room, x0:x1 + 2 * room]
        a, upper, lower, plate = (np.pad(m, ((room, room), (room, room)) + ((0, 0),) * (m.ndim - 2))[box] for m in (big, self.upper, self.lower, np.maximum(*plates)))
        light, h, w = a[..., :3].min(-1), *a.shape[:2]
        solid = ((light > .55) | (a[..., :3].max(-1) - light > .25)) & (a[..., 3] > .9)
        solid[(upper > .1) | (lower > .1)] = False
        solid = ~title.flood(np.pad(~solid, 1, constant_values=True), 0, 0)[1:-1, 1:-1]
        solid = title.flood(solid, room + (x1 - x0) // 2, room + (rim[3] - rim[2]) * K // 2)
        at = sides(fitted(points, np.array(title.around(title.burst(solid)))))
        inside = title.polygon(title.around(at), w, h, 2)
        # The plate around it: as wide as where nothing is near, and its points cut off as they are there.
        free = np.zeros((h, w), bool)
        free[:room + (rim[3] - rim[2]) * K // 2, :room + (x1 - x0) // 2] = True
        free &= plate < .01
        near = away(inside > .5, 2.4 * r)
        around = lambda v, over: np.minimum(title.polygon(title.around(at, v), w, h, over), np.clip(v * 1.5 + .5 - near, 0, 1))
        wide = min(np.arange(.4, 1.5, .1) * r, key=lambda v: float(((around(v, 1) - a[..., 3])[free] ** 2).sum()))
        dark = around(wide, 2)
        seen = np.zeros((h, w), bool)                           # (where the game's picture has its edge)
        seen[:top - y0 + room - round(1.3 * r), :left - x0 + room - round(1.3 * r)] = True
        dark = np.where(seen & (plate < .01), np.minimum(dark, a[..., 3]), dark)
        c = a[..., :3] / np.maximum(a[..., 3:], 1e-3)
        body = solid & (title.polygon(title.around(at, -r * .5), w, h, 1) > .99) & (c.max(-1) - c.min(-1) > .25)
        ys = np.nonzero(body.any(1))[0]
        body[:ys.max() - (ys.max() - ys.min()) // 5] = False    # (its color there, which changes from top to bottom in Deluxe's)
        fill = title.polygon(title.around(at, -r * .3), w, h, 2)[..., None]
        plain = 1 - fill + np.median(c[body], 0) * fill
        edge = np.median(c[(dark > .9) & (inside < .01) & (a[..., 3] > .9) & (plate < .01)], 0)
        plain = plain * inside[..., None] + edge * (1 - inside[..., None])
        hidden = np.maximum(upper, lower) * (inside < .5) if self.flat else np.clip(plate * 4, 0, 1)
        hidden = soft((hidden > .02).astype(np.float32), 2)[..., None]
        hidden = np.maximum(hidden, np.clip(1.5 - 2 * a[..., 3:], 0, 1))
        self.new = np.dstack([(c * (1 - hidden) + plain * hidden) * dark[..., None], dark]).astype(np.float32)
        self.new_at = x0 - room, y0 - room                      # where it is in the whole one
        print('logo: the star\'s plate is %.1f around it' % (wide / K))
