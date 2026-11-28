// Counter (T-209): the position switch B1 counts through the digital input K1 into the up counter K3 (CTU, PV 5); its Q
// lights the lamp P1 through the digital output K4. The button S1 resets the counter through K2. 13 checks, 18 points.
test.name('Count to five');

// One pulse of B1: 50 ms operated, 50 ms released.
function pulse()
{
	press('B1.switchManual', 0.05);
	wait(0.05);
}

wait(0.05);
test.expect('K3.CV', 0, {label: 'CV 0 at start'});
test.expect('P1.on', false, {label: 'P1 off at start'});

for (let i = 0; i < 4; ++i)
	pulse();
test.expect('K3.CV', 4, {label: 'four pulses counted', points: 2});
test.expect('P1.on', false, {label: 'P1 off below PV', points: 2});
pulse();
test.expect('K3.CV', 5, {label: 'fifth pulse counted'});
test.expect('P1.on', true, {label: 'P1 on at PV 5', points: 2});
pulse();
test.expect('K3.CV', 6, {label: 'counts on past PV'});
test.expect('P1.on', true, {label: 'P1 stays on past PV'});

// A switch held operated is one edge, not a count per step.
set('B1.switchManual', true);
wait(0.3);
set('B1.switchManual', false);
wait(0.05);
test.expect('K3.CV', 7, {label: 'a held switch counts once', points: 2});

// Reset: S1 sets CV to 0 and P1 goes off.
press('S1.switchManual', 0.1);
wait(0.05);
test.expect('K3.CV', 0, {label: 'S1 resets CV'});
test.expect('P1.on', false, {label: 'P1 off after reset'});

// Reset dominates: pulses while S1 is held are not counted; afterwards counting starts again.
set('S1.switchManual', true);
pulse();
pulse();
test.expect('K3.CV', 0, {label: 'reset dominates', points: 2});
set('S1.switchManual', false);
wait(0.05);
pulse();
test.expect('K3.CV', 1, {label: 'counts again after reset'});
