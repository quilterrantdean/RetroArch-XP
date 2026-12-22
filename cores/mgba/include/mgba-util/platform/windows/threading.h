/* Copyright (c) 2013-2015 Jeffrey Pfau
 *
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */
#ifndef WINDOWS_THREADING_H
#define WINDOWS_THREADING_H

#include <mgba-util/common.h>

#define THREAD_ENTRY DWORD WINAPI
typedef THREAD_ENTRY ThreadEntry(LPVOID);
#define THREAD_EXIT(RES) return RES

typedef HANDLE Thread;
typedef CRITICAL_SECTION Mutex;
typedef CONDITION_VARIABLE Condition;

static inline int MutexInit(Mutex* mutex) {
	InitializeCriticalSection(mutex);
	return GetLastError();
}

static inline int MutexDeinit(Mutex* mutex) {
	DeleteCriticalSection(mutex);
	return GetLastError();
}

static inline int MutexLock(Mutex* mutex) {
	EnterCriticalSection(mutex);
	return GetLastError();
}

static inline int MutexTryLock(Mutex* mutex) {
	if (TryEnterCriticalSection(mutex)) {
		return 0;
	}
	return 1;
}

static inline int MutexUnlock(Mutex* mutex) {
	LeaveCriticalSection(mutex);
	return GetLastError();
}

// Condition variables only exist from Vista on. Here one is an event that
// wakes everyone waiting on it, as the real one may too: whoever waits has to
// check again what it was waiting for.
static inline void xp_InitializeConditionVariable(CONDITION_VARIABLE* cond) {
	cond->Ptr = CreateEvent(NULL, TRUE, FALSE, NULL);
}

static inline BOOL xp_SleepConditionVariableCS(CONDITION_VARIABLE* cond, CRITICAL_SECTION* mutex, DWORD timeoutMs) {
	HANDLE event = cond->Ptr;
	DWORD result;
	if (!event) {
		return FALSE;
	}
	ResetEvent(event);
	LeaveCriticalSection(mutex);
	result = WaitForSingleObject(event, timeoutMs);
	EnterCriticalSection(mutex);
	return result == WAIT_OBJECT_0;
}

static inline void xp_WakeAllConditionVariable(CONDITION_VARIABLE* cond) {
	if (cond->Ptr) {
		SetEvent(cond->Ptr);
	}
}

static inline int ConditionInit(Condition* cond) {
	xp_InitializeConditionVariable(cond);
	return GetLastError();
}

static inline int ConditionDeinit(Condition* cond) {
	if (cond->Ptr) {
		CloseHandle(cond->Ptr);
		cond->Ptr = NULL;
	}
	return 0;
}

static inline int ConditionWait(Condition* cond, Mutex* mutex) {
	xp_SleepConditionVariableCS(cond, mutex, INFINITE);
	return GetLastError();
}

static inline int ConditionWaitTimed(Condition* cond, Mutex* mutex, int32_t timeoutMs) {
	xp_SleepConditionVariableCS(cond, mutex, timeoutMs);
	return GetLastError();
}

static inline int ConditionWake(Condition* cond) {
	xp_WakeAllConditionVariable(cond);
	return GetLastError();
}

static inline int ThreadCreate(Thread* thread, ThreadEntry entry, void* context) {
	*thread = CreateThread(NULL, 0, entry, context, 0, 0);
	return GetLastError();
}

static inline int ThreadJoin(Thread* thread) {
	DWORD error = WaitForSingleObject(*thread, INFINITE);
	if (error == WAIT_FAILED) {
		return GetLastError();
	}
	return 0;
}

static inline int ThreadSetName(const char* name) {
	UNUSED(name);
	return -1;
}

#if (__STDC_VERSION__ < 201112L) || (__STDC_NO_THREADS__ == 1)
typedef DWORD ThreadLocal;

static inline void ThreadLocalInitKey(ThreadLocal* key) {
	*key = TlsAlloc();
}

static inline void ThreadLocalSetKey(ThreadLocal key, void* value) {
	TlsSetValue(key, value);
}

static inline void* ThreadLocalGetValue(ThreadLocal key) {
	return TlsGetValue(key);
}
#endif

#endif
