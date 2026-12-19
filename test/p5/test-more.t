# the bundled Test::More: output and exit status as perl's (all tests pass here)
use strict;
use warnings;
use Test::More tests => 9;

ok(1, 'ok');
is(1 + 1, 2, 'is');
isnt("a", "b", 'isnt');
like("hello world", qr/wor/, 'like');
unlike("hello", qr/xyz/, 'unlike');
cmp_ok(3, '<', 5, 'cmp_ok');
is_deeply([1, { a => [2, 3] }], [1, { a => [2, 3] }], 'is_deeply');
can_ok('Test::More', 'ok');
SKIP: {
    skip "not here", 1;
    ok(0, 'skipped');
}
