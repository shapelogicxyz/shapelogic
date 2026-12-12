// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Solver's questions and notes around a run (cleanup item 13.2): a
// sliding or stacking run's note at its end, with Full Search after
// optimized paths found nothing (decision 0029); at Solve, the search type
// (full, optimized paths, Relaxed: search-type.ts); at Continue, the storage
// the paused search was saved in (every level, or only its newest moves),
// whether to carry one on as the relaxed puzzle when the type was changed
// to Relaxed (switch-offer.ts), and whether to carry on a search an earlier
// version saved from the start alone (decision 0033); after a run's end,
// what to do when the cache folder cannot be written (decision 0028); and
// when a sliding search stopped because its next move does not fit the
// cache disk ("Cache Disk Full", at the stop's note and at Continue), how
// to go on: with the offload folder (decision 0054), or by Free Disk and
// Continue, keeping the type or as the relaxed puzzle
// (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md), asked, or made by itself as
// Settings ▸ Solver's "When the disk fills" says. At Continue, when the
// Solver tab's options name none of the paused search (sliding.resumeAdvice's
// found), "Saved Search Found" offers to carry it on as it was made, the
// boxes set to match, or to start over (resume-text.ts); at Solve on a
// problem that is not paused, the saved searches of it that Solve would
// throw away are told first.
// What an answer does (a new run, Continue, Abort) is the workspace's,
// through `RunQuestionsHost`.

import type { SlideFreeDisk, SolveOptions } from '../../engine/api.generated.ts';
import { EngineError } from '../../engine/errors.ts';
import type { Store } from '../state/store.ts';
import { askChoice, tell, VIEW_LOGS } from '../shell/dialog.ts';
import type { DialogButton } from '../shell/dialog.ts';
import { prefs } from '../shell/prefs.ts';
import { chooseCacheFolder, chooseOffloadFolder, useOffloadWhenFull } from '../shell/settings.ts';
import { flash, reportError } from '../shell/status.ts';
import { noteWithAdvice } from './carry-text.ts';
import type { ResumeAdvice } from './carry-text.ts';
import type { OffloadPlace, SlideDiskStop } from './offload-offer.ts';
import { noteIsTrouble } from './problem-note.ts';
import {
  dropSavedButtons,
  dropSavedText,
  folderBytes,
  matchedFlash,
  resumeButtons,
  resumeOptions,
  resumeQuestion,
  tabChange,
} from './resume-text.ts';
import type { FoundSearch } from './resume-text.ts';
import { searchHelpLinkHtml } from './search-help.ts';
import { offersRelaxed, searchTypeText } from './search-type.ts';
import type { SearchType } from './search-type.ts';
import { freeDiskOptions, withRelaxed, withStorage } from './settings.ts';
import type { Family, SearchOptions } from './settings.ts';
import {
  notCarriedOnFlash,
  relaxedOffer,
  switchButtons,
  switchByItself,
  switchedFlash,
  switchText,
  switchTitle,
} from './switch-offer.ts';
import type { HalfBuiltAdvice, SwitchOffer } from './switch-offer.ts';

/** What the questions read of the workspace, and the runs an answer starts. */
export interface RunQuestionsHost {
  readonly store: Pick<Store, 'generation' | 'snapshot' | 'engine'>;
  /** Resolves when a problem's run has ended. */
  whenEnded(problem: string): Promise<unknown>;
  /** Whether the autosave carries a problem's run on (its pause is not the user's). */
  carriesOn(problem: string): boolean;
  family(): Family;
  /** Whether a run call is under way (Solve, Continue, Pause, Abort). */
  calling(): boolean;
  /** Full Search: solve the problem again, searching every stop. */
  searchFully(problem: string): Promise<void>;
  /** Continue the problem's paused solve with the options it was started with. */
  carryOn(problem: string): Promise<void>;
  /** The options the problem's run was started with (the workspace's launchOptions). */
  optionsOf(problem: string): SolveOptions;
  /** Continue the problem's paused solve with these options. */
  carryOnWith(problem: string, options: SolveOptions): Promise<void>;
  /** Stores the problem's Relaxed puzzle box (the type a switch as the relaxed puzzle makes). */
  setRelaxed(problem: string, on: boolean): Promise<void>;
  /** Abort the problem's solve. */
  abortSolve(problem: string): Promise<void>;
  /** What the cache folder's disk has free now, in bytes; null when not known (the demo). */
  diskFree(): Promise<number | null>;
  /** The Solver tab's options of the problem shown. */
  searchOptions(): SearchOptions;
  /** Sets boxes of the Solver tab, stored with the problem shown (the workspace's setOption). */
  setOptions(change: Partial<SearchOptions>): Promise<void>;
  /**
   * Counts a call as an edit under way until it settles (Edits.track): the
   * lookups between Solve and its call, so that a page waiting for the
   * edits (`#stage[data-busy]`) sees the Solve coming.
   */
  track<T>(p: Promise<T>): Promise<T>;
}

/**
 * What Continue's questions answer: the options to carry the solve on
 * with, Start Over (the workspace solves again with the options shown), or
 * null (canceled: the solve stays paused).
 */
export type ContinueAnswer = SolveOptions | 'startOver' | null;

/** Free Disk and Continue's offers at Continue, read again, and the options they go from. */
interface FreshOffers {
  /** The run's options with the type its saved search has (the board's own where the box was ticked since). */
  base: SolveOptions;
  keep: SlideFreeDisk | null;
  relaxed: SlideFreeDisk | null;
  /** The cache folder's disk free now, for a stop held by the free space. */
  freeNow?: number;
}

/** The questions and notes of the Solver's runs. */
export class RunQuestions {
  private readonly host: RunQuestionsHost;
  /** Problems whose cache folder question is open (askFolder): asked once at a time. */
  private readonly askingFolder = new Set<string>();

  constructor(host: RunQuestionsHost) {
    this.host = host;
  }

  /**
   * A sliding or stacking run's note when it ends (the original's
   * bt_message of the solver note): whether a missing solution is proven,
   * the search gave up at a limit, or (a stacking search paused) where it
   * was saved. Not for a pause to autosave, which carries on (a pause the
   * user asked for meanwhile is told).
   */
  async tellNote(problem: string): Promise<void> {
    const store = this.host.store;
    const gen = store.generation;
    await this.host.whenEnded(problem);
    if (gen !== store.generation || this.host.carriesOn(problem)) {
      return;
    }
    try {
      const st = await store.engine.call('solve.status', { problem });
      if (st.note === null || gen !== store.generation) {
        return;
      }
      if (this.host.family() === 'sliding') {
        // stopped before a move the cache disk has no room for: the offload
        // folder (decision 0054) and Free Disk and Continue
        if (
          st.slideDiskStop !== null &&
          st.state === 'paused' &&
          (await this.offerSwitch(
            problem,
            st.note,
            st.slideDiskStop,
            st.progress.searchDepth,
            'note',
          )) !== false
        ) {
          return;
        }
        const p = await store.engine.call('problem.get', { problem });
        if (gen !== store.generation) {
          return;
        }
        if (p.slideGrid > 0 && p.solutions === 0 && p.state === 'solved') {
          await this.offerFullSearch(problem, st.note);
          return;
        }
      }
      tell(noteWithAdvice(st.note), noteIsTrouble(st.note));
    } catch (e) {
      if (!(e instanceof EngineError) || e.errc !== 'not_found') {
        reportError(e, 'The solver’s note could not be read');
      }
    }
  }

  /**
   * A sliding search stopped, saved, because its next move does not fit the
   * cache disk (solve.status's slideDiskStop): "Cache Disk Full"
   * (switch-offer.ts), with Keep Going (Slower) where the offload folder
   * would let it go on (decision 0054: the folder chosen first when none is
   * set, slideOffloadWhenFull turned on; at Continue only while the search
   * does not use it already), Free Disk and Continue where the stop offers
   * it (freeDisk, keeping the type) and as the relaxed puzzle
   * (freeDiskRelaxed, which ticks the Relaxed puzzle box), Drop the
   * Half-Built Move and Continue where the stop came before a move whose
   * work a pause kept and it has not the room (resumeAdvice's halfBuilt:
   * sliding.dropHalfBuilt, then Continue as it is), or Pause (the
   * solve left paused; key `stop`); each button a row with its description
   * beside it. At Continue the switches' room and the disk's free space are
   * read again (freshOffers): the stop's were of the stop. At the
   * note (`at` 'note') an answer that goes on continues the solve, and with
   * Settings ▸ Solver's "When the disk fills: Switch by itself" the default
   * switch is made without asking where it has room; false when nothing is
   * offered (the note is the caller's to tell). At Continue: the options
   * of a switch chosen, true for the offload folder (Continue goes on as
   * ever), 'asIs' for a plain Continue, false when nothing is offered (no
   * question asked), null when canceled.
   */
  async offerSwitch(
    problem: string,
    note: string | null,
    stop: SlideDiskStop,
    move: number,
    at: 'note' | 'continue',
    options?: SolveOptions,
  ): Promise<SolveOptions | boolean | 'asIs' | null> {
    const gen = this.host.store.generation;
    // (the demo has no offload folder: nothing of it to offer)
    const info = stop.offload ? await window.slApp.offloadFolder() : null;
    const offloadOffered =
      info !== null && (at === 'note' || !prefs.slideOffloadWhenFull || info.folder === null);
    const folder = info?.folder ?? null;
    const place: OffloadPlace | null =
      folder === null ? null : { folder, free: info?.use?.free ?? null };
    const run = (): SolveOptions => options ?? this.host.optionsOf(problem);
    // at Continue the stop's offers and room are of the stop: read again
    // (the user may have freed disk or raised the limit since)
    const fresh: FreshOffers =
      at === 'continue'
        ? await this.freshOffers(problem, run(), stop)
        : { base: run(), keep: stop.freeDisk, relaxed: stop.freeDiskRelaxed };
    // what the pause kept of the move it cut short, and its room where
    // Continue stopped before it: the drop is offered then
    const halfBuilt = await this.halfBuiltOf(problem, fresh.base);
    if (gen !== this.host.store.generation) {
      return null;
    }
    const offer: SwitchOffer = {
      at,
      stop,
      ...(offloadOffered ? { offload: place } : {}),
      keep: fresh.keep,
      relaxed: fresh.relaxed,
      move,
      ...(fresh.freeNow === undefined ? {} : { freeNow: fresh.freeNow }),
      halfBuilt,
    };
    const dropOffered = halfBuilt?.room != null && !halfBuilt.room.fits;
    if (!offloadOffered && offer.keep === null && offer.relaxed === null && !dropOffered) {
      return false;
    }
    const byItself = prefs.slideWhenFull === 'Switch by itself' ? switchByItself(offer) : null;
    let k: string | null = byItself;
    if (k === null) {
      const text = `${note === null ? '' : `${note}\n\n`}${switchText(offer)}`;
      k = await askChoice('diskFull', switchTitle(offer), text, switchButtons(offer));
    } else {
      flash(switchedFlash(move, k === 'freeDiskRelaxed', halfBuilt), 6000);
    }
    if (gen !== this.host.store.generation) {
      return null;
    }
    if (k === 'freeDisk' || k === 'freeDiskRelaxed') {
      const relaxed = k === 'freeDiskRelaxed';
      const o = freeDiskOptions(fresh.base, relaxed);
      // the type the switch makes is the problem's from now on: its later
      // Continue finds the search by it (Free Disk and Continue of the
      // board's own search, the box ticked since, ticks it off again)
      if (relaxed || (run().sliding?.relaxed === true && fresh.base.sliding?.relaxed !== true)) {
        await this.host.setRelaxed(problem, relaxed);
      }
      if (at === 'continue') {
        return o;
      }
      if (this.host.calling()) {
        flash(notCarriedOnFlash('freeDisk'), 8000);
      } else {
        await this.host.carryOnWith(problem, o);
      }
      return true;
    }
    if (k === 'dropHalfBuilt' && halfBuilt !== null) {
      try {
        await this.host.store.engine.call('sliding.dropHalfBuilt', { folder: halfBuilt.folder });
      } catch (e) {
        reportError(e, 'The half-built move was not dropped');
        return null;
      }
      if (gen !== this.host.store.generation) {
        return null;
      }
      if (at === 'continue') {
        return 'asIs';
      }
      if (this.host.calling()) {
        // (the move is dropped all the same, as asked)
        flash(notCarriedOnFlash('dropHalfBuilt'), 8000);
      } else {
        await this.host.carryOn(problem);
      }
      return true;
    }
    if (k !== 'offload') {
      return at === 'note' ? true : k === 'plain' ? 'asIs' : null;
    }
    if (place === null && !(await chooseOffloadFolder())) {
      return null;
    }
    try {
      await useOffloadWhenFull();
    } catch (e) {
      reportError(e, 'The setting was not taken');
      return null;
    }
    if (at === 'note') {
      if (this.host.calling()) {
        flash(notCarriedOnFlash('offload'), 8000);
      } else {
        await this.host.carryOn(problem);
      }
    }
    return true;
  }

  /**
   * The half-built move of the problem's paused search that a Continue with
   * these options carries on (sliding.resumeAdvice's halfBuilt); null with
   * none, or where it cannot be read.
   */
  private async halfBuiltOf(
    problem: string,
    options: SolveOptions,
  ): Promise<HalfBuiltAdvice | null> {
    try {
      return (await this.host.store.engine.call('sliding.resumeAdvice', { problem, options }))
        .halfBuilt;
    } catch {
      return null;
    }
  }

  /**
   * Free Disk and Continue's offers at Continue of a solve paused at its
   * disk stop, read again from sliding.resumeAdvice (its carry.freeDisk, by
   * the switch's own room check), not the stop's, which were worked out at
   * the stop: keeping the type, and as the relaxed puzzle where the stop
   * offered it; a switch resumeAdvice no longer makes is not offered, and
   * where it cannot be read the stop's offer stays. The options go from the
   * saved search's type: the board's own where the Relaxed puzzle box was
   * ticked since (resumeAdvice of the options with it off finds that
   * search). For a stop held by the free space, the disk's free space now.
   */
  private async freshOffers(
    problem: string,
    options: SolveOptions,
    stop: SlideDiskStop,
  ): Promise<FreshOffers> {
    const advise = (o: SolveOptions): Promise<ResumeAdvice | null> =>
      this.host.store.engine
        .call('sliding.resumeAdvice', { problem, options: o })
        .catch(() => null);
    let base = options;
    if (options.sliding?.relaxed === true) {
      const own = await advise(withRelaxed(options, false));
      if (own?.savedAs === 'full' || own?.savedAs === 'cut') {
        base = withRelaxed(options, false);
      }
    }
    const offerOf = (a: ResumeAdvice | null, was: SlideFreeDisk | null): SlideFreeDisk | null =>
      a === null ? was : a.carryOn === 'none' ? null : (a.carry?.freeDisk ?? was);
    const keep =
      stop.freeDisk === null
        ? null
        : offerOf(await advise(freeDiskOptions(base, false)), stop.freeDisk);
    const relaxed =
      stop.freeDiskRelaxed === null || base.sliding?.relaxed === true
        ? stop.freeDiskRelaxed
        : offerOf(await advise(freeDiskOptions(base, true)), stop.freeDiskRelaxed);
    const free = stop.byLimit ? null : await this.host.diskFree().catch(() => null);
    return { base, keep, relaxed, ...(free === null ? {} : { freeNow: free }) };
  }

  /**
   * Optimized paths found no solution (decision 0029): the note, and a
   * full search of every stop offered in its place.
   */
  private async offerFullSearch(problem: string, note: string): Promise<void> {
    const gen = this.host.store.generation;
    const k = await askChoice('optimizedNoPath', 'No Solution with Optimized Paths', note, [
      { key: 'ok', label: 'OK' },
      {
        key: 'full',
        label: 'Full Search',
        kind: 'pri',
        default: true,
        tip: 'Solve again, searching every stop',
      },
    ]);
    if (k !== 'full' || gen !== this.host.store.generation || this.host.calling()) {
      return;
    }
    await this.host.searchFully(problem);
  }

  /**
   * Continue on a sliding puzzle (sliding.resumeAdvice): the options the
   * paused search goes on with, 'startOver' when Saved Search Found's Start
   * Over was chosen, or null when a question was canceled or dismissed (the
   * solve stays paused). Paused at its disk stop, "Cache Disk Full" is asked
   * first (offerSwitch). A paused search goes on in the
   * storage it was saved in, whatever the setting of a new Solve says
   * (savedAs): only its newest moves (efficiency), every level (full), or,
   * cut by Free Disk and Continue, by that switch alone (cut). The type is
   * the options': a search of the board's own puzzle with the Relaxed puzzle
   * box ticked since (a full search of it, or one keeping its newest moves:
   * savedAs window) asks whether to carry it on as the relaxed puzzle (the
   * switch from every level, or the later relaxed switch, refused with why
   * where it does not apply) or as it was. And a search an earlier version
   * saved from the start alone, where a new search would go from both ends
   * (decision 0033), asks whether to carry it on so, saying that Abort, then
   * Solve, uses the far faster search. One question at most: once "Cache
   * Disk Full" was answered with a plain Continue, the search goes on as it
   * was saved, with nothing more asked (the Relaxed puzzle box ticked off
   * again where the switch would have asked, as Continue as It Was does).
   * Options that name none of the paused search, where resumeAdvice finds
   * it under others (found), ask "Saved Search Found" (askResume): carried
   * on as it was made, or started over; after "Cache Disk Full" it goes on
   * as it was made unasked. What found does not name is left to the
   * engine's refusal of the Continue, which the workspace shows.
   */
  async askContinue(problem: string, options: SolveOptions): Promise<ContinueAnswer> {
    let move = 0;
    // a question was answered already: Continue asks no second one
    let asked = false;
    try {
      const st = await this.host.store.engine.call('solve.status', { problem });
      move = st.progress.searchDepth;
      if (st.slideDiskStop !== null) {
        const r = await this.offerSwitch(
          problem,
          null,
          st.slideDiskStop,
          move,
          'continue',
          options,
        );
        if (r === null) {
          return null;
        }
        if (r === 'asIs') {
          asked = true;
        } else if (typeof r !== 'boolean') {
          return r;
        }
      }
    } catch (e) {
      if (!(e instanceof EngineError) || e.errc !== 'not_found') {
        reportError(e, 'The solve’s state could not be read');
      }
    }
    const advise = (o: SolveOptions): Promise<ResumeAdvice | null> =>
      this.host.store.engine
        .call('sliding.resumeAdvice', { problem, options: o })
        .catch((e: unknown) => {
          reportError(e, 'The saved search could not be looked at');
          return null;
        });
    const advice = await advise(options);
    if (advice === null) {
      return options;
    }
    const relaxedNow = options.sliding?.relaxed === true;
    let o = options;
    switch (advice.savedAs) {
      case 'efficiency':
        o = withStorage(options, 'newest');
        break;
      case 'cut':
        o = withStorage(options, 'switch');
        break;
      case 'window': {
        // the board's own search keeping its newest moves, the box ticked
        // since: as it was, or the later relaxed switch
        const r = asked
          ? await this.asItWas(problem, options, 'window')
          : await this.askRelaxed(problem, options, 'window', move, advise, advice.halfBuilt);
        if (r === null) {
          return null;
        }
        o = r;
        break;
      }
      case 'full': {
        // of the board's own puzzle, the box ticked since (its advice with
        // the box off finds it too), or of the relaxed puzzle from the first
        // move
        // (one an earlier version saved from the start alone no switch takes up)
        const own = relaxedNow ? await advise(withRelaxed(options, false)) : null;
        if (own?.savedAs === 'full' && own.fromStartAlone) {
          o = withStorage(withRelaxed(options, false), 'full');
        } else if (own?.savedAs === 'full') {
          // (the half-built move of that search, the board's own: its
          // advice with the box off, not the ticked box's)
          const r = asked
            ? await this.asItWas(problem, options, 'full')
            : await this.askRelaxed(problem, options, 'full', move, advise, own.halfBuilt);
          if (r === null) {
            return null;
          }
          o = r;
        } else {
          o = withStorage(options, 'full');
        }
        break;
      }
      case 'none': {
        // the options name none of the paused search: the one found under
        // others carried on as it was made, or started over
        if (advice.found === null) {
          break;
        }
        const r = await this.askResume(options, advice.found, asked);
        if (r === null || r === 'startOver') {
          return r;
        }
        asked ||= r.asked;
        o = r.options;
        break;
      }
    }
    let last = advice;
    if (o !== options) {
      const again = await advise(o);
      if (again === null) {
        return o;
      }
      last = again;
    }
    if (!last.fromStartAlone || asked) {
      return o;
    }
    const k = await askChoice(
      'fromStartAlone',
      'Carry On the Slower Search?',
      'This solve was paused in an earlier version, which searched from the start only. This version searches from the start and from the goal until the two meet, which is far faster: a solve of hours can take seconds.\n\nThe saved search can only be carried on as it began, from the start alone. To use the faster search instead, press Cancel, then Abort and Solve: Abort throws the saved search away, and Solve begins a new search from both ends.\n\nCarrying on is only reasonable when the search has already run for a long time and is likely very close to its end.',
      [
        {
          key: 'cancel',
          label: 'Cancel',
          kind: 'pri',
          default: true,
          tip: 'Leave the solve paused (Abort, then Solve, searches again from both ends)',
        },
        {
          key: 'continue',
          label: 'Continue',
          tip: 'Carry on the saved search to its end, from the start alone',
        },
      ],
    );
    return k === 'continue' ? o : null;
  }

  /**
   * "Saved Search Found" at Continue (resume-text.ts): the paused search
   * the Solver tab's options do not name, with its type, depth and the
   * boxes that differ (its storage, disk and folders under Details), and
   * Continue as <Type> (the default: the boxes set to match it through the
   * host, so the next Continue names it too, flashed, and the options that
   * carry it on as it was made and kept), Start Over ('startOver', never
   * the default) or Cancel (null). Not asked, but carried on so, when the
   * boxes are as they must be already (a page that guessed the run's
   * options) or a question was answered before (`asked`: "Cache Disk Full"
   * answered with a plain Continue, which goes on as the search was saved).
   * `asked` in the answer: whether this asked.
   */
  private async askResume(
    options: SolveOptions,
    found: FoundSearch,
    asked: boolean,
  ): Promise<{ options: SolveOptions; asked: boolean } | 'startOver' | null> {
    const gen = this.host.store.generation;
    const now = this.host.searchOptions();
    const change = tabChange(now, found);
    const ask = !asked && Object.keys(change).length > 0;
    if (ask) {
      const q = resumeQuestion(found, change, now);
      const k = await askChoice('resumeSaved', q.title, q.text, resumeButtons(found.type), {
        wide: true,
        details: q.details,
      });
      if (gen !== this.host.store.generation || (k !== 'continue' && k !== 'startOver')) {
        return null;
      }
      if (k === 'startOver') {
        return k;
      }
    }
    if (Object.keys(change).length > 0) {
      try {
        await this.host.setOptions(change);
      } catch (e) {
        reportError(e, 'The Solver tab’s options were not set');
        return null;
      }
      if (gen !== this.host.store.generation) {
        return null;
      }
    }
    flash(matchedFlash(change, found.type), 5000);
    return { options: resumeOptions(options, found), asked: ask };
  }

  /**
   * The folders of a problem's saved searches (solve.searchFolders), for
   * askDropSaved; none when they cannot be read (Solve then goes on as it
   * did before the warning).
   */
  async savedFolders(problem: string): Promise<string[]> {
    try {
      return (
        await this.host.track(this.host.store.engine.call('solve.searchFolders', { problem }))
      ).folders;
    } catch {
      return [];
    }
  }

  /**
   * Solve on a sliding problem that is not paused while the cache holds
   * saved searches of it (`folders`, savedFolders': a copy of the puzzle
   * saved before its solve was paused, a solve undone): Solve throws them
   * away, so "Saved Search Found" tells them first, with the disk they take
   * (the cache listing) and their folders under Details. True to solve
   * (none saved, or Start Over), false when canceled (Cancel is the
   * default).
   */
  async askDropSaved(folders: readonly string[]): Promise<boolean> {
    if (folders.length === 0) {
      return true;
    }
    const gen = this.host.store.generation;
    const items = await window.slApp.cacheItems().catch(() => null);
    if (gen !== this.host.store.generation) {
      return false;
    }
    const q = dropSavedText(items === null ? null : folderBytes(items, folders), folders);
    const k = await askChoice('dropSaved', q.title, q.text, dropSavedButtons(), {
      wide: true,
      details: q.details,
    });
    return k === 'startOver' && gen === this.host.store.generation;
  }

  /**
   * Continue with the type changed to Relaxed, of a paused search of the
   * board's own puzzle (`from`: one that keeps every level, or one keeping
   * its newest moves): "Continue as the Relaxed Puzzle?" (switch-offer.ts),
   * from resumeAdvice of the switch (Free Disk and Continue as Relaxed; the
   * later relaxed switch, relaxedFromWindow, refused with carryWhy on a
   * board of 3 or more empty cells). The options of the answer: the switch,
   * or the search as it was saved (Optimized Paths, its storage); null when
   * canceled.
   */
  private async askRelaxed(
    problem: string,
    options: SolveOptions,
    from: 'full' | 'window',
    move: number,
    advise: (o: SolveOptions) => Promise<ResumeAdvice | null>,
    halfBuilt: HalfBuiltAdvice | null,
  ): Promise<SolveOptions | null> {
    const gen = this.host.store.generation;
    const switched = withRelaxed(
      withStorage(options, from === 'full' ? 'switch' : 'laterRelaxed'),
      true,
    );
    const advice = await advise(switched);
    if (advice === null || gen !== this.host.store.generation) {
      return null;
    }
    const made = advice.carryOn !== 'none' ? advice.carry : null;
    const offer: SwitchOffer = {
      at: 'type',
      stop: null,
      keep: null,
      relaxed: relaxedOffer(made),
      move: made === null ? move : made.from[0] + made.from[1],
      from,
      ...(made === null ? {} : { bytes: made.bytes }),
      why: advice.carryWhy,
      halfBuilt,
    };
    const k = await askChoice(
      'switchRelaxed',
      switchTitle(offer),
      switchText(offer),
      switchButtons(offer),
    );
    if (gen !== this.host.store.generation) {
      return null;
    }
    if (k === 'asItWas') {
      return this.asItWas(problem, options, from);
    }
    return k === 'freeDiskRelaxed' ? switched : null;
  }

  /**
   * Continue as It Was of a paused search of the board's own puzzle whose
   * Relaxed puzzle box was ticked since: the options it was saved with
   * (Optimized Paths, its storage), and the box ticked off again, since it
   * says what the search is, so that the next Continue does not ask once
   * more.
   */
  private async asItWas(
    problem: string,
    options: SolveOptions,
    from: 'full' | 'window',
  ): Promise<SolveOptions> {
    await this.host.setRelaxed(problem, false);
    return from === 'full'
      ? withStorage(withRelaxed(options, false), 'full')
      : withStorage(options, 'fromWindow');
  }

  /**
   * Solve on a sliding puzzle whose Automatically use optimized paths is
   * off (decision 0029): when the board fits a grid (sliding.gridAdvice),
   * which search this solve makes: every stop, the grid's stops, or, with
   * nested slides on a board that has the relaxed puzzle, the relaxed
   * puzzle on the grid's stops (docs/PLAN_FINISHED/SLIDE-SWITCH-PLAN.md, "The
   * model"). 'full' too when the board fits no grid; null when the question
   * was canceled. `options` are the Solver's: nested slides decide whether
   * Relaxed is offered, and the Relaxed puzzle box which choice is the
   * default.
   */
  async askSearchType(problem: string, options: SolveOptions): Promise<SearchType | null> {
    let advice;
    try {
      advice = await this.host.track(
        this.host.store.engine.call('sliding.gridAdvice', { problem }),
      );
    } catch (e) {
      reportError(e, 'The board could not be looked at for optimized paths');
      return 'full';
    }
    if (advice.grid === 0) {
      return 'full';
    }
    const board = { ...advice, nested: options.sliding?.nestedSlides === true };
    const three = offersRelaxed(board);
    const pick: SearchType = three && options.sliding?.relaxed === true ? 'relaxed' : 'optimized';
    const buttons: DialogButton[] = [
      { key: 'cancel', label: 'Cancel', tip: 'Solve nothing' },
      {
        key: 'full',
        label: 'Full Search',
        tip: 'Search every stop: the fewest moves, or proof that there is no solution',
      },
      {
        key: 'optimized',
        label: 'Optimized Paths',
        tip: 'Search only the stops on the grid',
      },
    ];
    if (three) {
      buttons.push({
        key: 'relaxed',
        label: 'Relaxed',
        tip: 'Search the stops on the grid as the relaxed puzzle, where a small piece alone in a cell may be anywhere in it',
      });
    }
    for (const b of buttons) {
      if (b.key === pick) {
        b.kind = 'pri';
        b.default = true;
      }
    }
    // About the Search Types opens over the question, which stays open
    const k = await askChoice('searchType', 'Choose Search Type', searchTypeText(board), buttons, {
      foot: searchHelpLinkHtml(),
    });
    return k === 'full' || k === 'optimized' || k === 'relaxed' ? k : null;
  }

  /**
   * A sliding or stacking run that paused before its search began because
   * its cache folder could not be written (decision 0028; a drive that is
   * gone, a folder without write access): whether to choose another cache
   * folder, try again with the folder as it is, or abort the solve. Asked
   * after any run's end (a run of another problem, one the autosave carried
   * on); Escape leaves the solve paused for Continue.
   */
  async askFolder(problem: string): Promise<void> {
    const store = this.host.store;
    const gen = store.generation;
    if (this.askingFolder.has(problem)) {
      return;
    }
    this.askingFolder.add(problem);
    try {
      let st;
      try {
        st = await store.engine.call('solve.status', { problem });
      } catch (e) {
        if (!(e instanceof EngineError) || e.errc !== 'not_found') {
          reportError(e, 'The solve’s state could not be read');
        }
        return;
      }
      const f = st.folderFailure;
      if (f === null || st.state !== 'paused') {
        return;
      }
      const p = store.snapshot?.problems.find((q) => q.id === problem);
      const name = p === undefined ? 'the problem' : p.name !== '' ? p.name : `problem ${p.label}`;
      for (;;) {
        if (gen !== store.generation) {
          return;
        }
        const k = await askChoice(
          'cacheUnwritable',
          'Cache Folder Can’t Be Written',
          `The solve of ${name} is paused before its search began: the search can’t write its files in the cache folder.\n\n${f.folder}: ${f.reason}.\n\nChoose another cache folder, try again with the cache folder as it is (once its drive is back, say), or abort the solve.`,
          [
            VIEW_LOGS,
            {
              key: 'abort',
              label: 'Abort Solve',
              kind: 'danger',
              tip: 'Throw the solve away: its solutions and its paused state',
            },
            {
              key: 'retry',
              label: 'Try Again',
              tip: 'Continue the solve with the cache folder as it is',
            },
            {
              key: 'choose',
              label: 'Choose Folder…',
              kind: 'pri',
              default: true,
              tip: 'Choose another cache folder in Settings, then continue the solve',
            },
          ],
        );
        if (gen !== store.generation) {
          return;
        }
        if (k === 'choose' && !(await chooseCacheFolder())) {
          // not changed (canceled, or refused): asked again
          continue;
        }
        if (k === 'choose' || k === 'retry') {
          await this.host.carryOn(problem);
        } else if (k === 'abort') {
          await this.host.abortSolve(problem);
        } else {
          flash('The solve stays paused: Continue tries again');
        }
        return;
      }
    } finally {
      this.askingFolder.delete(problem);
    }
  }
}
