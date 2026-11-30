// Logic gates (T-209): the logic switches S1 (A) and S2 (B) drive AND K1, OR K2, NAND K3, NOR K4, XOR K5 and NOT K6 (of
// A); the indicators P1 to P6 show the outputs. Every row of the truth table: 4 rows x 6 outputs, 24 checks, 24 points.
test.name('Truth table');
const gates = [
	['P1', 'AND', (a, b) => a && b],
	['P2', 'OR', (a, b) => a || b],
	['P3', 'NAND', (a, b) => !(a && b)],
	['P4', 'NOR', (a, b) => !(a || b)],
	['P5', 'XOR', (a, b) => a !== b],
	['P6', 'NOT A', (a, b) => !a],
];

for (const [a, b] of [[false, false], [false, true], [true, false], [true, true]])
{
	set('S1.switchManual', a);
	set('S2.switchManual', b);
	wait(0.01);	// the gates settle in the step of the switch
	for (const [lamp, name, output] of gates)
		test.expect(lamp + '.on', output(a, b), {label: name + ' with A=' + (a ? 1 : 0) + ' B=' + (b ? 1 : 0)});
}
