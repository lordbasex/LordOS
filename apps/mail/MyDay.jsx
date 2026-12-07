// MyDay.jsx — the My Day panel (Mail roadmap stage 1): this month's grid, and today's and tomorrow's events and to-dos of
// every calendar and list (lord-maild's, the same data Calendar and Reminders read). Read-only: a click opens the
// Calendar or Tasks view in this window.
import { View, Text, useTheme, t, ScrollView, Hairline, usePim, calendars, calendarEvents, reminders, formatTime } from '@lordos/sdk';
import { useState } from 'react';
import { MiniMonth, useLoad, useNow, sod, addDays, ymd } from '../calendar/ui.jsx';

function Item({ color, title, detail, onClick }) {
  const th = useTheme();
  return (
    <View onClick={onClick} style={{ flexDirection: 'row', gap: 8, paddingVertical: 5 }}>
      <View style={{ width: 3, borderRadius: 2, backgroundColor: color || th.accent }} />
      <View style={{ flex: 1, gap: 1, overflow: 'hidden' }}>
        <Text style={{ fontSize: 12, fontWeight: 600, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{title}</Text>
        {detail ? <Text style={{ fontSize: 11, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{detail}</Text> : null}
      </View>
    </View>
  );
}

function Day({ label, events, todos, onOpen }) {
  const th = useTheme();
  return (
    <View style={{ gap: 0 }}>
      <Text style={{ fontSize: 11, fontWeight: 700, color: th.textDim, marginTop: 8, marginBottom: 2, textAlign: 'start' }}>{label}</Text>
      {events.map((ev) => (
        <Item key={`e${ev.cal}|${ev.uid}|${ev.start}`} color={ev.color} title={ev.title || t('calendar.untitled')}
          detail={[ev.allDay ? t('mail.myDay.allDay') : `${formatTime(new Date(ev.start))}–${formatTime(new Date(ev.end))}`, ev.loc].filter(Boolean).join(' · ')}
          onClick={() => onOpen('calendar')} />
      ))}
      {todos.map((it) => (
        <Item key={`r${it.list}|${it.uid}`} color={it.color} title={it.title || t('reminders.untitled')}
          detail={it.dueAllDay || !it.due ? t('mail.myDay.task') : `${t('mail.myDay.task')} · ${formatTime(new Date(it.due))}`} onClick={() => onOpen('tasks')} />
      ))}
      {!events.length && !todos.length ? <Text style={{ fontSize: 12, color: th.textDim, paddingVertical: 4, textAlign: 'start' }}>{t('mail.myDay.nothing')}</Text> : null}
    </View>
  );
}

export function MyDay({ width = 260, onOpen }) {
  const th = useTheme();
  const rev = usePim();
  const now = useNow(60000);
  const today = sod(new Date(now)), tomorrow = addDays(today, 1), after = addDays(today, 2);
  const [picked, setPicked] = useState(null);
  const evQ = useLoad(() => calendarEvents.range(today.getTime(), after.getTime()), [rev, ymd(today)]);
  const todoQ = useLoad(() => reminders.items(), [rev]);
  const calQ = useLoad(() => calendars.list(), [rev]);
  // the calendars hidden in Calendar stay hidden here
  const hidden = new Set((calQ.data || []).filter((c) => c.hidden).map((c) => c.id));
  const events = (evQ.data || []).filter((e) => !hidden.has(e.cal));
  const covers = (e, d) => {
    if (!e.allDay) return e.start < addDays(d, 1).getTime() && e.end > d.getTime();
    const k = ymd(d);
    return e.edate ? e.sdate <= k && k < e.edate : e.sdate === k;     // an all-day event's end date is the day after
  };
  const on = (d) => events.filter((e) => covers(e, d)).sort((a, b) => (b.allDay - a.allDay) || a.start - b.start);
  const open = (todoQ.data || []).filter((x) => !x.done && x.due != null && !hidden.has(x.list));
  // today's to-dos include the overdue ones
  const todosToday = open.filter((x) => x.due < tomorrow.getTime()).sort((a, b) => a.due - b.due);
  const todosTomorrow = open.filter((x) => x.due >= tomorrow.getTime() && x.due < after.getTime()).sort((a, b) => a.due - b.due);
  return (
    <View style={{ width, backgroundColor: th.sidebarBg }}>
      <Hairline edge="start" />
      <ScrollView style={{ flex: 1 }}>
        <View style={{ paddingHorizontal: 14, paddingVertical: 12, gap: 4 }}>
          <MiniMonth value={picked} today={new Date(now)} cell={Math.floor((width - 28) / 7)} onPick={(d) => { setPicked(d); onOpen('calendar'); }} />
          <Day label={t('mail.myDay.today')} events={on(today)} todos={todosToday} onOpen={onOpen} />
          <Day label={t('mail.myDay.tomorrow')} events={on(tomorrow)} todos={todosTomorrow} onOpen={onOpen} />
        </View>
      </ScrollView>
      <View style={{ paddingHorizontal: 14, paddingVertical: 8 }}>
        <Hairline edge="top" />
        <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.myDay.footer')}</Text>
      </View>
    </View>
  );
}
