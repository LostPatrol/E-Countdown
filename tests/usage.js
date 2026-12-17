// Measure stock supply progress and the actual countdown in an isolated Sandbox.
async function scenario(ctx) {
    const {pawn, pc} = ctx.peer;
    const stats = get(pawn, 'PawnStatsComponent');
    const stat = key => StaticFindObject('/Game/GameElements/PawnStats/PST_'+key+'.PST_'+key);
    const usage = stat('UsageSpeed'), supply = stat('ResupplySpeed');
    const value = x => call(stats, 'GetStatValue', x);
    const use = call(pawn, 'GetUseComponent');
    const hud = actors('InitCave_C').find(x => name(x.GetClass()).includes('/Game/ECountdown/'));
    assert(name(hud) && value(usage) === 1 && value(supply) === 1, 'clean baseline', name(hud));
    const pod = spawn(ctx.peer, load(asset('/Game/WeaponsNTools/SupplyPod/BP_SupplyPod_Ammo')), {X:-750,Y:0,Z:5});
    await until(() => Math.abs(pos(pod).X) < 1, 'supply landed', 22000);
    await wait(1800);
    teleport(pawn, {X:-175,Y:0,Z:76});
    await wait(500);
    call(pc, 'SetControlRotation', {Pitch:-8,Yaw:0,Roll:0});
    await wait(700);
    const parts = actors('SingleUsableComponent').filter(x => name(call(x,'GetOwner')) === name(pod));
    assert(parts.length === 4 && parts.every(x => name(get(x,'UseSpeedStat')) === name(supply)
        && get(x,'useDuration') === 4), 'stock resupply slots', parts.length);

    const results = [];
    async function measure(id, expected, ms) {
        const rows = [];
        const key = windowEvent({op:'key',code:69,ms});
        const start = Date.now();
        while (Date.now() - start < ms + 500) {
            const u = call(use,'GetActiveUsable');
            const label = get(hud,'Label');
            const time = call(statics,'GetTimeSeconds',pawn);
            if (name(u) && name(call(u,'GetOwner')) === name(pod)) {
                rows.push({time, progress:get(u,'Progress'), nominal:get(hud,'LastNominal'),
                    sample:get(hud,'SampleProgress'), seconds:get(hud,'DisplayedSeconds'),
                    text:attempt(() => call(get(label,'SecondsText'),'GetText')),
                    visible:attempt(() => get(label,'Visibility'))});
            }
            await wait(30);
        }
        await key;
        signal(id, JSON.stringify(rows));
        const live = rows.filter(x => x.progress > 0);
        const first = live.find(x => x.seconds > 0 && x.nominal > 0 && x.text && x.visible !== 1);
        const a = live[0], b = live[live.length-1];
        assert(first && live.length > 15 && a.progress < 0.05, id+' active', [live.length, first]);
        const measured = (b.progress-a.progress)/(b.time-a.time);
        const result = {id, usage:value(usage), supply:value(supply), expected, measured,
            first, duration:b.time-a.time, final:b.progress, lastText:b.text};
        log('measurement', result);
        assert(Math.abs(measured-expected)<0.012, id+' stock progress', measured);
        if (id === 'stacked') assert(b.progress > 0.97 && Math.abs(b.time-a.time-1/expected)<0.1
            && b.text === '0.1s' && !name(call(use,'GetActiveUsable')), 'completed before release', result);
        results.push(result);
        await wait(700);
    }
    await measure('baseline', 1/4, 1450);
    call(stats,'AddModifier',usage,0.1);
    assert(Math.abs(value(usage)-1.1)<0.001,'usage multiplier',value(usage));
    await measure('usage', 1.1/4, 1450);
    // Isolate the no-specific-stat path on the same interaction.
    for (const part of parts) SetProperty(part,'UseSpeedStat',null);
    assert(parts.every(x => !name(get(x,'UseSpeedStat'))), 'no action stat', true);
    await measure('general', 1.1/4, 1450);
    for (const part of parts) SetProperty(part,'UseSpeedStat',supply);
    assert(parts.every(x => name(get(x,'UseSpeedStat')) === name(supply)), 'restored action stat', true);
    call(stats,'AddModifier',supply,1.5);
    assert(Math.abs(value(supply)-1.5)<0.001,'resupply multiplier',value(supply));
    await measure('stacked', 1.1*1.5/4, 3000);
    for (const {id, expected, first} of results) {
        const remaining = (1-first.sample)/expected;
        assert(Math.abs(first.nominal-expected)<0.001 && Math.abs(first.seconds-remaining)<0.06
            && Math.abs(parseFloat(first.text)-remaining)<0.11, id+' first displayed time', first);
    }
}
