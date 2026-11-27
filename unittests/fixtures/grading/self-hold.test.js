// Grading fixture (T-205): a self-hold with a dominant stop. S1 starts, S2 stops, the indicator P1 shows the output.
// Points: 8 in all. T-208 replaces this fixture with the logic-contactor done-when test.
test.name('self-hold');
wait(0.05);
test.expect('P1.on', false, {label: 'off at start'});
set('S1.switchManual', true);
wait(0.05);
test.expect('P1.on', true, {label: 'starts'});
set('S1.switchManual', false);
wait(0.05);
test.expect('P1.on', true, {label: 'self-hold', points: 2});
press('S2.switchManual', 0.05);
wait(0.05);
test.expect('P1.on', false, {label: 'stops'});
set('S1.switchManual', true);
set('S2.switchManual', true);
wait(0.05);
test.expect('P1.on', false, {label: 'stop dominant', points: 3});
