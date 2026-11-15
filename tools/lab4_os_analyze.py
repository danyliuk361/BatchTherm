"""Supplement (do not replace) Lab3's decoder with measured OS evidence."""
from pathlib import Path
from bisect import bisect_left
import argparse,json,re,hashlib
from lab3_analyze import fields,summary

def vcd(path):
    names={};levels={};rises={};falls={};t=0;rows=[]
    for line in path.open():
        if line.startswith('$timescale'):assert '1ns' in line
        elif line.startswith('$var'):
            a=line.split();names[a[3]]=a[4]
        elif line.startswith('#'):t=int(line[1:])/1000
        elif line[:1] in ('0','1'):
            name=names.get(line[1:].strip());value=int(line[0]);old=levels.get(name)
            if old==value:continue
            levels[name]=value
            if old==0 and value:rises.setdefault(name,[]).append(t)
            if old==1 and not value:falls.setdefault(name,[]).append(t)
            if name in ('TASK0','TASK1','TASK2'):
                identity=sum((levels.get('TASK'+str(i),0)<<i) for i in range(3))
                rows.append([t,identity])
    # Simultaneous bit updates keep only the final task code at that timestamp.
    compact=[]
    for row in rows:
        if compact and compact[-1][0]==row[0]:compact[-1]=row
        else:compact.append(row)
    def widths(name):
        down=falls.get(name,[]);values=[]
        for start in rises.get(name,[]):
            i=bisect_left(down,start)
            if i<len(down):values.append(round(down[i]-start,3))
        return values
    pairs=[];targets=rises.get('BENCH_TARGET',[])
    for start in rises.get('BENCH_SOURCE',[]):
        i=bisect_left(targets,start)
        if i<len(targets) and targets[i]-start<10000:pairs.append(round(targets[i]-start,3))
    tick=rises.get('TICK',[])
    return {'end_us':t,'tick_width_us':summary(widths('TICK')),
            'tick_period_us':summary([round(b-a,3) for a,b in zip(tick,tick[1:])]),
            'notify_wire_us':summary(pairs),'notify_wire_samples_us':pairs,
            'task_trace':compact,'source_channels':sorted(set(names.values()))}

def analyze(folder):
    lines=(folder/'uart.log').read_text(errors='replace').splitlines()
    get=lambda prefix:[fields(s) for s in lines if s.startswith(prefix)]
    tasks=get('TASK ');os_rows=get('OS ');heaps=get('HEAP ');clocks=get('CLOCK ')
    benches=get('BENCH ');inversion_raw=get('INVERSION ')
    inversion=[x for x in inversion_raw if 'mutex' in x and 'wait_us' in x]
    result={'run':json.loads((folder/'run.json').read_text()),'tasks':tasks,'os':os_rows,'heap':heaps,'clock':clocks,
      'task_notify_us':summary([a['latency_us'] for a in benches if a.get('kind')==1]),
      'isr_notify_us':summary([a['latency_us'] for a in benches if a.get('kind')==2]),
      'binary_semaphore_wait_us':summary([a['wait_us'] for a in inversion if a['mutex']==0]),
      'mutex_wait_us':summary([a['wait_us'] for a in inversion if a['mutex']==1]),
      'queue':get('QUEUE '),'starvation':get('STARVE '),'stack_no_hook':get('STACK_NOHOOK '),
      'fatal_lines':[s for s in lines if 'FATAL ' in s],'raw_sha256':hashlib.sha256((folder/'uart.log').read_bytes()).hexdigest(),
      'malformed_inversion_rows':len(inversion_raw)-len(inversion),
      'limits':['TIM3 and VCD are simulator clocks, not physical oscillator calibration.',
                'Legacy MET wall intervals include preemption/blocking and can overlap. Their sum is not RTOS pure CPU.',
                'TASK runtime_us is kernel residence since scheduler startup; cpu_us is window residence excluding instrumented SysTick/UART/TIM14 ISR.',
                'cpu_us includes kernel calls/context code charged to the resident task. GPIO tick gate excludes wrapper entry/exit.',
                'Context notification latency includes API, dispatch and measurement overhead; it is an end-to-end cost, not a single assembly instruction.']}
    if any(x.get('method')=='HAL_ms' for x in clocks):
        result['limits'].append('RTOS counters are quantised to 1000 us: zero tick/ISR/notification durations do not mean zero cost. Use independent native GPIO/VCD for fine timing; millisecond CPU attribution is approximate.')
    capture=folder/'capture.vcd'
    if capture.is_file():result['vcd']=vcd(capture)
    (folder/'os-metrics.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n')
    if result['run']['mode'] in ['s2','rehearsal']:
        target=folder/'S2.result.json';final=json.loads(target.read_text())
        checks={'os_heap_sampled':len(heaps)>=3,
                'os_heap_stable':bool(heaps) and len({(h['free'],h['min_free']) for h in heaps})==1,
                'no_os_fatal':not result['fatal_lines'],
                'all_six_tasks_measured':len(tasks)==6,
                'task_stacks_have_margin':bool(tasks) and all(t['stack_free']>0 for t in tasks),
                'msp_has_margin':bool(os_rows) and all(o['msp']<1536 for o in os_rows),
                'no_tx_capture_loss':bool(os_rows) and all(o['tx_fail']==0 for o in os_rows)}
        final['checks'].update(checks);final['valid']=all(final['checks'].values())
        final['os_metrics']='os-metrics.json';target.write_text(json.dumps(final,ensure_ascii=False,indent=2)+'\n')
        if not final['valid']:raise SystemExit('S2 OS validation failed')
    print('OS metrics saved:',folder.name,'tasks',len(tasks),'fatal',len(result['fatal_lines']))
    return result
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('directory',type=Path);a=p.parse_args();analyze(a.directory)
