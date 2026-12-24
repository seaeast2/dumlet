"""Cross stateful language features with independent nested input traversals."""
from textwrap import dedent, indent
from typing import NamedTuple


class Traversal(NamedTuple):
    name: str
    body: str
    inputs: list
    helpers: str = ''


def _traversals():
    # The marker is always in the scope that defines v. Inline the operation
    # here to exercise nested branch joins, loop backedges and cleanup.
    yield Traversal('triangle', '''
        for (int row = 1; row <= 6; row++) {
            for (int col = 0; col < row; col++) {
                if ((row + col) % 3 == 0) continue;
                int v = row * row + col;
                @visit
            }
        }
    ''', [r * r + c for r in range(1, 7) for c in range(r) if (r + c) % 3])

    yield Traversal('digits', '''
        int number = 105;
        while (number < 170) {
            int rest = number;
            do {
                int v = rest % 10;
                rest /= 10;
                @visit
            } while (rest > 0);
            number += 13;
        }
    ''', [int(d) for n in range(105, 170, 13) for d in reversed(str(n))])

    yield Traversal('switch', '''
        for (int i = 0; i < 17; i++) {
            int v = i;
            switch (i % 4) {
                case 0: v *= 3; break;
                case 1: v += i < 8 ? 5 : 9; break;
                case 2: v ^= 7; break;
                default: v = 27 - i; break;
            }
            @visit
        }
    ''', [(3*i, i + (5 if i < 8 else 9), i ^ 7, 27-i)[i % 4] for i in range(17)])

    yield Traversal('sentinel', '''
        int[] data = {4, 9, 0, 8, 3, 0, 1, 7, 6, 2, 0};
        int pos = 0;
        for (int group = 0; group < 3; group++) {
            while (pos < 11) {
                int digit = data[pos++];
                if (digit == 0) break;
                int v = 10 * group + digit;
                @visit
            }
        }
        delete data;
    ''', [10*g + d for g, group in enumerate(((4, 9), (8, 3), (1, 7, 6, 2))) for d in group])

    yield Traversal('guard', '''
        int[] weights = {7, 4, 19, 3, 12, 8};
        for (int i = -2; i <= 7; i++) {
            if (i < 0 || (i < 6 && weights[i] > i)) {
                int v = i < 0 ? -i : weights[i] * 2;
                @visit
            }
        }
        delete weights;
    ''', [2, 1] + [2*w for i, w in enumerate([7, 4, 19, 3, 12, 8]) if w > i])

    yield Traversal('popcount', '''
        for (int i = 1; i <= 23; i++) {
            int ones = countBits(i);
            if ((ones & 1) != 0) {
                int v = countBits(i + ones) + i;
                @visit
            }
        }
    ''', [i + bin(i + bin(i).count('1')).count('1')
          for i in range(1, 24) if bin(i).count('1') % 2], '''
        int countBits(int n) {
            if (n == 0) return 0;
            return countBits(n >> 1) + (n & 1);
        }
    ''')

    yield Traversal('zigzag', '''
        int[] order = {2, 0, 3, 1};
        for (int row = 0; row < 4; row++) {
            for (int col = 0; col < 4; col++) {
                int ix = (row & 1) == 0 ? col : 3 - col;
                int v = order[order[ix]] * 4 + row;
                @visit
            }
        }
        delete order;
    ''', [4*n + r for r in range(4) for n in ([3, 2, 1, 0] if r % 2 == 0 else [0, 1, 2, 3])])

    yield Traversal('fixedpoint', '''
        for (int i = 1; i < 11; i++) {
            float x = (float)i * 0.5f;
            while (x < 8.0f) {
                int v = (int)(x * 3.0f + 0.5f);
                @visit
                x *= 2.0f;
            }
        }
    ''', [(i * scale * 3 + 1) // 2 for i in range(1, 11)
          for scale in (1, 2, 4, 8) if i * scale < 16])


class Feature(NamedTuple):
    name: str
    definitions: str
    setup: str
    visit: str
    cleanup: str
    outputs: list


def _features(values):
    # Each reference computes the sequence observed at the call sites. No
    # Dumlet compiler, VM run, or test snapshot is used to form an answer.
    state = 3
    outputs = []
    for v in values:
        state += 2 * (v + 2)
        outputs.append(state + v)
    yield Feature('ancestor', '''
        class Base {
            int state;
            Base() { state = 3; }
            int weight(int n) { return n; }
            int add(int n) { state += this.weight(n); return state; }
        }
        class Middle extends Base {
            int weight(int n) { return Base.weight(n) + 2; }
        }
        class Leaf extends Middle {
            int weight(int n) { return Middle.weight(n) * 2; }
            int add(int n) { return Base.add(n) + n; }
        }
    ''', 'Base actor = new Leaf();', 'int item = actor.add(v);', 'delete actor;', outputs)

    state = 0
    outputs = []
    for v in values:
        state += v + 1
        outputs.append(state * 3 + v)
    yield Feature('dual-interface', '''
        interface Writer { void append(int n); }
        interface Reader { int sample(int bias); }
        class Buffer implements Writer, Reader {
            int size;
            Buffer() { size = 0; }
            void append(int n) { size += n + 1; }
            int sample(int bias) { return size * 3 + bias; }
        }
    ''', '''
        Buffer dataStore = new Buffer();
        Writer writer = dataStore;
        Reader reader = dataStore;
    ''', '''
        writer.append(v);
        int item = reader.sample(v);
    ''', 'delete dataStore;', outputs)

    state = 1
    outputs = []
    for v in values:
        state = (state * 5 + v) % 257
        outputs.append(state)
    yield Feature('nested-box', '''
        class Box<T> {
            T cell;
            T read() { return cell; }
            void write(T value) { cell = value; }
        }
        <T> T identity(T arg) { return arg; }
    ''', '''
        Box<int> inner = new Box<int>();
        Box<Box<int> > outer = new Box<Box<int> >();
        outer.write(inner);
        inner.write(1);
    ''', '''
        outer.read().write(identity<int>((inner.read() * 5 + v) % 257));
        int item = outer.read().read();
    ''', '''
        delete outer;
        delete inner;
    ''', outputs)

    state = 0
    outputs = []
    for v in values:
        state += v * 2 + 1
        outputs.append(state)
    yield Feature('closure', '''
        class Meter { int level; }
        int applyTwice((int)->int update, int n) {
            update(n);
            return update(n + 1);
        }
    ''', '''
        Meter meter = new Meter();
        meter.level = 0;
        (int)->int tick = (int change)->int {
            meter.level += change;
            return meter.level;
        };
    ''', 'int item = applyTwice(tick, v);', '''
        delete tick;
        delete meter;
    ''', outputs)

    state = 0
    outputs = []
    for v in values:
        for mark in ([v + 1, v] if v % 2 else [v]):
            state = (state * 7 + mark) % 1009
        outputs.append(state + (3 * v if v % 2 else v))
    yield Feature('local-return', '''
        int drops = 0;
        class Token {
            int mark;
            Token(int n) { mark = n; }
            ~Token() { drops = (drops * 7 + mark) % 1009; }
        }
        int consume(int n) {
            local Token outer = new Token(n);
            if ((n & 1) != 0) {
                local Token inner = new Token(n + 1);
                return n * 3;
            }
            return n;
        }
    ''', '', '''
        int subtotal = consume(v);
        int item = drops + subtotal;
    ''', '', outputs)

    text = ''
    outputs = []
    for v in values:
        text += ('A', '눈', '🙂')[v % 3]
        outputs.append(ord(text[v % len(text)]) + len(text.encode('utf8')))
    yield Feature('utf8', '''
        class Log {
            string text;
            int append(int n) {
                if (n % 3 == 0) text += "A";
                else if (n % 3 == 1) text += "눈";
                else text += "🙂";
                return text[n % text.Length] + text.ByteLength;
            }
        }
    ''', 'Log journal = new Log();', 'int item = journal.append(v);', 'delete journal;', outputs)

    flags = 0
    outputs = []
    for v in values:
        flags ^= 1 << (v % 3)
        outputs.append(flags + (v if flags & 5 == 5 else 0))
    yield Feature('enum-flags', '''
        enum Flag { None, A = 1, B = 2, C = 4 }
        Flag choose(int n) {
            if (n % 3 == 0) return Flag.A;
            return n % 3 == 1 ? Flag.B : Flag.C;
        }
    ''', 'Flag flags = Flag.None;', '''
        flags ^= choose(v);
        Flag both = Flag.A | Flag.C;
        int item = (int)flags + ((flags & both) == both ? v : 0);
    ''', '', outputs)

    outputs = [v * (3 if v % 2 else 1) for v in values]
    yield Feature('reflection', '''
        class Piece { int weight() { return 1; } }
        class King extends Piece { int weight() { return 3; } }
        int inspect(Piece p, int n) {
            if (p is King) {
                type actual = p.GetType();
                if (actual == typeof(King)) return p.weight() * n;
                return 999;
            }
            return p.GetType() == typeof(Piece) ? n : 998;
        }
    ''', '''
        Piece pawn = new Piece();
        Piece king = new King();
    ''', '''
        Piece selected = (v & 1) == 0 ? pawn : king;
        int item = inspect(selected, v);
    ''', '''
        delete king;
        delete pawn;
    ''', outputs)

    seen = set()
    outputs = []
    for v in values:
        repeated = v % 8 in seen
        seen.add(v % 8)
        outputs.append(sum(1 << x for x in seen) + (256 if repeated else 0))
    yield Feature('overload', '''
        class Mask {
            int bits;
            Mask() { bits = 0; }
            void operator|=(int value) { bits |= value; }
            bool operator[](int bit) { return (bits & (1 << bit)) != 0; }
            int operator&(int value) { return bits & value; }
        }
    ''', 'local Mask mask = new Mask();', '''
        int bit = v & 7;
        bool repeated = mask[bit];
        mask |= 1 << bit;
        int item = (mask & 255) + (repeated ? 256 : 0);
    ''', '', outputs)

    outputs = [v * v if v % 3 == 0 else v + 7 for v in values]
    yield Feature('generic-reader', '''
        interface Reader<T> { T read(); }
        class Slot<T> implements Reader<T> {
            T value;
            T read() { return value; }
        }
        int select(Reader<bool> condition, Reader<int> data) {
            if (condition.read()) return data.read() * data.read();
            return data.read() + 7;
        }
    ''', '''
        Slot<bool> predicate = new Slot<bool>();
        Slot<int> numberSlot = new Slot<int>();
    ''', '''
        predicate.value = v % 3 == 0;
        numberSlot.value = v;
        int item = select(predicate, numberSlot);
    ''', '''
        delete predicate;
        delete numberSlot;
    ''', outputs)

    buckets = [0, 1, 2]
    outputs = []
    for v in values:
        buckets[v % 3] += v
        outputs.append(buckets[(v + 1) % 3] + 2 * buckets[v % 3])
    yield Feature('object-array', '''
        class Bucket { int size; Bucket(int n) { size = n; } }
    ''', '''
        Bucket[] bins = new Bucket[3];
        for (int k = 0; k < 3; k++) bins[k] = new Bucket(k);
    ''', '''
        int slot = v % 3;
        bins[slot].size += v;
        int item = bins[(slot + 1) % 3].size + bins[slot].size * 2;
    ''', '''
        for (int k = 0; k < 3; k++) delete bins[k];
        delete bins;
    ''', outputs)

    outputs = [sum(values[max(0, i-2):i+1]) for i in range(len(values))]
    yield Feature('linked-window', '''
        class Link {
            int value;
            Link previous;
            Link(int n, Link older) { value = n; previous = older; }
            int recent(int count) {
                if (count <= 1 || previous == null) return value;
                return value + previous.recent(count - 1);
            }
        }
    ''', 'Link head = null;', '''
        head = new Link(v, head);
        int item = head.recent(3);
    ''', '''
        while (head != null) {
            Link previous = head.previous;
            delete head;
            head = previous;
        }
    ''', outputs)


def _join(*parts):
    return '\n'.join(dedent(part).strip() for part in parts if part)


def cases():
    for traversal in _traversals():
        for feature in _features(traversal.inputs):
            assert len(feature.outputs) == len(traversal.inputs)
            total = 0
            for item in feature.outputs:
                total = (total * 31 + item) % 1000003
            visit = _join(feature.visit, 'total = (total * 31 + item) % 1000003;')
            body = dedent(traversal.body)
            level = body.split('@visit')[0].rsplit('\n', 1)[1]
            body = body.replace(level + '@visit', indent(visit, level))
            main = _join(feature.setup, 'int total = 0;', body, feature.cleanup,
                         'printf("%d", total);', 'return total;')
            source = _join('void printf(string fmt,int value);',
                           traversal.helpers, feature.definitions, 'int main() {')
            yield (feature.name + '-' + traversal.name,
                   source + '\n' + indent(main, '    ') + '\n}\n', total)
