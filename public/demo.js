// Central ATS - dados simulados quando o jogo não está aberto.
// Um Peterbilt rodando num circuito de Los Angeles a Las Vegas.
"use strict";

const DEMO = {
  start: Date.now(),
  route: [
    [0, 0], [1800, -400], [3600, -300], [5200, 600], [6000, 2200],
    [5400, 3900], [3800, 4700], [1900, 4400], [600, 3300], [-300, 1700],
  ],
  totalKm: 612,
};

function demoTelemetry() {
  const t = (Date.now() - DEMO.start) / 1000;
  const r = DEMO.route;
  const segs = r.map((p, i) => {
    const q = r[(i + 1) % r.length];
    return { p, q, len: Math.hypot(q[0] - p[0], q[1] - p[1]) };
  });
  const loop = segs.reduce((a, s) => a + s.len, 0);
  const speed = 88 + 14 * Math.sin(t / 9) + 6 * Math.sin(t / 2.3); // km/h
  let d = (t * 140) % loop;
  let seg = segs[0];
  for (const s of segs) {
    if (d <= s.len) { seg = s; break; }
    d -= s.len;
  }
  const f = d / seg.len;
  const dx = seg.q[0] - seg.p[0];
  const dz = seg.q[1] - seg.p[1];
  // heading SCS: 0 = norte (-z), cresce no sentido anti-horário
  let heading = Math.atan2(-dx, -dz) / (2 * Math.PI);
  if (heading < 0) heading += 1;
  const remainingKm = Math.max(0, DEMO.totalKm - ((t * 0.9) % DEMO.totalKm));
  const gameMin = 8 * 60 + Math.floor(t * 0.5); // segunda, 08:00

  return {
    demo: true,
    connected: true,
    game: { connected: true, gameName: "ATS", paused: false, version: "demo", time: gameMin, nextRestStopTime: Math.max(0, 7 * 60 - (Math.floor(t * 0.5) % (7 * 60))) },
    truck: {
      make: "Peterbilt", model: "579",
      speed, cruiseControlOn: false, cruiseControlSpeed: 0,
      odometer: 152340 + t * 0.03,
      displayedGear: speed > 80 ? 12 : 11,
      engineRpm: 1100 + (speed - 74) * 18 + 60 * Math.sin(t * 3), engineRpmMax: 2100,
      fuel: 600 - ((t * 0.4) % 450), fuelCapacity: 1135, fuelAverageConsumption: 0.36,
      oilTemperature: 92, waterTemperature: 86, batteryVoltage: 13.9, airPressure: 120,
      throttle: 0.55 + 0.3 * Math.sin(t / 4), brake: 0, retarder: 0, retarderSteps: 3, forwardGears: 18,
      adblue: 61, adblueCapacity: 80, engineOn: true, lightsBeamLowOn: true,
      wearEngine: 0.03, wearTransmission: 0.02, wearCabin: 0.05, wearChassis: 0.04, wearWheels: 0.06,
      placement: { x: seg.p[0] + dx * f, y: 12, z: seg.p[1] + dz * f, heading },
    },
    trailer: { attached: true, name: "Bobinas de aço", mass: 18400, cargoDamage: 0.01, wear: 0.02 },
    job: {
      income: 48250,
      sourceCity: "Los Angeles", sourceCompany: "Steeler",
      destinationCity: "Las Vegas", destinationCompany: "Bushnell Farms",
      deliveryTime: 8 * 60 + 11 * 60,
    },
    navigation: {
      estimatedDistance: remainingKm * 1000,
      estimatedTime: Math.round((remainingKm / 85) * 60),
      speedLimit: speed > 90 ? 105 : 89,
    },
  };
}
