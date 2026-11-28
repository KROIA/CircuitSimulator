// Traffic light (T-209): the switch S1 enables the clock G1 (10 s, 5 s high = red); the on-delay timer K3 (4 s) adds
// yellow to the end of red, in the go phase (K1, K2) the pulse timer K4 gives 3 s of green and the on-delay timer K5
// (3 s) then 2 s of yellow. The indicators P1 red, P2 yellow, P3 green. 17 checks, 21 points.
test.name('Light sequence');

wait(0.5);
test.expect('P1.on', false, {label: 'red off while S1 is off'});
test.expect('P2.on', false, {label: 'yellow off while S1 is off'});
test.expect('P3.on', false, {label: 'green off while S1 is off'});

set('S1.switchManual', true);
const t0 = now();
function at(t)
{
	wait(t0 + t - now());
}

at(2);
test.expect('P1.on', true, {label: 'red', points: 2});
test.expect('P2.on', false, {label: 'no yellow in red'});
test.expect('P3.on', false, {label: 'no green in red'});
at(4.5);
test.expect('P1.on', true, {label: 'red and yellow: red'});
test.expect('P2.on', true, {label: 'red and yellow: yellow', points: 2});
at(6.5);
test.expect('P3.on', true, {label: 'green', points: 2});
test.expect('P1.on', false, {label: 'no red in green'});
test.expect('P2.on', false, {label: 'no yellow in green'});
at(9);
test.expect('P2.on', true, {label: 'yellow after green'});
test.expect('P3.on', false, {label: 'green off in yellow'});
at(12);
test.expect('P1.on', true, {label: 'red again after 10 s'});
test.expectNever('P3.on', true, {from: t0, to: t0 + 4.9, label: 'never green in the first red phase', points: 2});

set('S1.switchManual', false);
wait(0.1);
test.expect('P1.on', false, {label: 'red off after S1'});
test.expect('P3.on', false, {label: 'green off after S1'});
