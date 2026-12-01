// Schedule.jsx — the schedule send sheet (Mail roadmap stage 2; docs/MAIL.md "Schedule send"): presets, a month, a time
// and a time zone, and a line that says when the message goes and who sends it. lord-maild turns the wall time in that
// zone into UTC (`tz`); it keeps the message in its outbox and sends it when it is due, with Mail closed too, or at the
// next start when the computer was off. A Microsoft account with Graph on (stage 5) hands it to its server instead, which
// sends it at its time with the computer off (graph.c); without Graph it uses the same queue.
import { View, Text, useTheme, t, Button, TextInput, Dropdown, formatDate, formatTime, mailRequest, isOauthAccount } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { MiniMonth } from '../calendar/ui.jsx';
import { Sheet } from './Setup.jsx';
import { schedulePresets, localMs, validWall, scheduleProblem, parseTime, pad2, zoneChoices, zoneCity, utcOffsetLabel } from './schedulemodel.js';

// wall time in zone → UTC ms (lord-maild), or this computer's own time when lord-maild can't answer and the zone is local
export async function wallToUtc(wall, zone, local) {
  try {
    const r = await mailRequest('tz', { zone: zone || undefined, wall });
    if (Number.isFinite(r.utc)) return { utc: r.utc, offset: r.offset };
  } catch (e) { /* an older lord-maild */ }
  if (!zone || zone === local) { const utc = localMs(wall); return { utc, offset: -new Date(utc).getTimezoneOffset() * 60 }; }
  return { utc: NaN, offset: NaN };
}

let zonesCache = null;
async function loadZones() {
  if (zonesCache) return zonesCache;
  try { const r = await mailRequest('tz-zones', {}); zonesCache = { zones: Array.isArray(r.zones) ? r.zones : [], local: r.local || '' }; } catch (e) { zonesCache = { zones: [], local: '' }; }
  return zonesCache;
}

export function whenText(ms) {
  const d = new Date(ms);
  return t('mail.schedule.when', { date: formatDate(d, 'long'), time: formatTime(d) });
}

// account: the sending account (its kind of sign-in decides the note); initial: ms of a message being rescheduled
export function ScheduleSheet({ account, initial, onCancel, onSchedule }) {
  const th = useTheme();
  const now = Date.now();
  const start = initial ? new Date(initial) : (() => { const x = new Date(now + 3600000); x.setMinutes(0, 0, 0); return x; })();
  const [day, setDay] = useState(new Date(start.getFullYear(), start.getMonth(), start.getDate()));
  const [time, setTime] = useState(`${pad2(start.getHours())}:${pad2(start.getMinutes())}`);
  const [zones, setZones] = useState({ zones: [], local: '' });
  const [zone, setZone] = useState('');
  const [utc, setUtc] = useState({ utc: NaN, offset: NaN });
  useEffect(() => { loadZones().then((z) => { setZones(z); setZone((cur) => cur || z.local); }); }, []);
  const tm = parseTime(time);
  const wall = tm ? { y: day.getFullYear(), mo: day.getMonth() + 1, d: day.getDate(), h: tm.h, mi: tm.mi } : null;
  const key = wall ? `${wall.y}-${wall.mo}-${wall.d}-${wall.h}-${wall.mi}-${zone}` : '';
  useEffect(() => {
    let live = true;
    if (!wall || !validWall(wall)) { setUtc({ utc: NaN, offset: NaN }); return undefined; }
    wallToUtc(wall, zone, zones.local).then((r) => { if (live) setUtc(r); });
    return () => { live = false; };
  }, [key]);
  const problem = !tm ? 'time' : scheduleProblem(utc.utc, Date.now());
  const presets = schedulePresets(now);
  const pick = async (w) => {
    const r = await wallToUtc(w, zones.local, zones.local);
    if (!scheduleProblem(r.utc, Date.now())) onSchedule(r.utc);
  };
  const zoneOpts = zoneChoices(zones.zones, zones.local).slice(0, 600).map((z) => [z, z === zones.local ? t('mail.schedule.zoneLocal', { city: zoneCity(z) }) : z.replace(/_/g, ' ')]);
  const microsoft = account && isOauthAccount(account);
  return (
    <Sheet width={560}>
      <Text style={{ fontSize: 16, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t('mail.schedule.title')}</Text>
      <View style={{ flexDirection: 'row', gap: 16 }}>
        <View style={{ width: 220, gap: 4 }}>
          {presets.map((p) => {
            const ms = localMs(p.wall);
            return (
              <View key={p.id} onClick={() => pick(p.wall)} focusable style={{ paddingHorizontal: 10, paddingVertical: 7, borderRadius: 8, backgroundColor: th.control }}>
                <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t(`mail.schedule.preset.${p.id}`)}</Text>
                <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{`${formatDate(new Date(ms), 'short')}, ${formatTime(new Date(ms))}`}</Text>
              </View>
            );
          })}
        </View>
        <View style={{ flex: 1, gap: 8 }}>
          <MiniMonth value={day} today={new Date(now)} cell={36} onPick={(d) => setDay(d)} />
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
            <Text style={{ width: 70, fontSize: 12, color: th.textDim, textAlign: 'end' }}>{t('mail.schedule.time')}</Text>
            <View style={{ width: 80 }}><TextInput value={time} onChange={setTime} spellCheck={false} writing={false} /></View>
          </View>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
            <Text style={{ width: 70, fontSize: 12, color: th.textDim, textAlign: 'end' }}>{t('mail.schedule.zone')}</Text>
            {zoneOpts.length ? <Dropdown small width={230} value={zone} onChange={setZone} options={zoneOpts} />
              : <Text style={{ fontSize: 12, color: th.text }}>{t('mail.schedule.zoneThis')}</Text>}
          </View>
          {zone && Number.isFinite(utc.offset) ? <Text style={{ fontSize: 11, color: th.textDim, marginStart: 78, textAlign: 'start' }}>{`${zoneCity(zone)} (${utcOffsetLabel(utc.offset)})`}</Text> : null}
        </View>
      </View>
      <View style={{ padding: 10, borderRadius: 8, backgroundColor: th.control, gap: 4 }}>
        <Text style={{ fontSize: 13, color: problem ? '#ff453a' : th.text, textAlign: 'start' }}>
          {problem === 'time' ? t('mail.schedule.badTime') : problem === 'past' ? t('mail.schedule.past') : problem === 'far' ? t('mail.schedule.far') : whenText(utc.utc)}
        </Text>
        <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{microsoft && account.graph ? t('mail.schedule.noteMicrosoftServer', { name: 'Microsoft' }) : microsoft ? t('mail.schedule.noteMicrosoft') : t('mail.schedule.noteImap')}</Text>
      </View>
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.close')} onClick={onCancel} />
        <Button primary disabled={!!problem} label={t('mail.schedule.schedule')} onClick={() => { if (!problem) onSchedule(utc.utc); }} />
      </View>
    </Sheet>
  );
}


