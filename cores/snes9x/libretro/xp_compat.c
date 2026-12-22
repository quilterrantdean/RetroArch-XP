/* Compatibilidade com o Windows XP para a build MinGW do Snes9x.
 *
 * A libstdc++ estatica que o MinGW actual traz foi compilada para o
 * Vista ou superior: as suas condicoes de variavel usam as APIs
 * ConditionVariable nativas e o GetThreadId, que so existem a partir
 * do Windows Vista. Como o core nao usa threads C++ directamente, estas
 * referencias so aparecem porque algum objecto da libstdc++ (ou do
 * winpthreads) e puxado para a ligacao - e no XP real a DLL nem carrega:
 * o loader falha com ERROR_PROC_NOT_FOUND ("The specified procedure
 * could not be found"), mesmo antes de o core correr.
 *
 * Este ficheiro define essas cinco funcoes localmente, so com APIs que
 * o XP tem, para que as referencias da libstdc++ liguem aqui em vez de
 * criarem entradas na tabela de imports do kernel32. E ligado apenas
 * na build platform=win (ver o bloco XP no fim do Makefile).
 *
 * A libstdc++ do MinGW chama estas funcoes via dllimport, ou seja
 * atraves de ponteiros __imp_InitializeConditionVariable e afins.
 * Definir so as funcoes nao chega: o linker continuaria a ir buscar
 * os stubs ao libkernel32.a (e colidia com as definicoes daqui). Por
 * isso cada funcao vem tambem com o seu ponteiro __imp_ a apontar
 * para a implementacao local, e os nomes publicos sao wrappers finos
 * sobre essa implementacao - assim nenhum endereco e tirado de uma
 * funcao declarada dllimport. ATENCAO: as implementacoes xp_impl_*
 * tem de ser WINAPI (stdcall) como os wrappers: quem chama via __imp_
 * usa a convencao do Windows, e uma implementacao cdecl desalinhava
 * a stack em cada chamada e corrompia o endereco de retorno.
 *
 * As condicoes de variavel sao as de sempre: um semaforo conta os
 * wakeups e um contador guarda quantas threads estao a espera, tudo
 * sob uma seccao critica. Acordar a mais nao e problema (a especificacao
 * permite wakeups espurios e quem espera volta a testar a sua
 * condicao); perder um wakeup e que nao pode acontecer, e o desenho
 * garante que nao acontece: o Wake deposita um token no semaforo
 * sempre que ve algum waiter, e o token fica la mesmo que o waiter
 * ainda nao esteja parado no Wait.
 *
 * Nao ha API de destruicao de uma ConditionVariable, por isso o estado
 * alocado no Initialize nunca e libertado. Sao poucos bytes por
 * variavel e os cores criam um punhado delas; e o preco de nao ter
 * SRWLOCK no XP.
 */

#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>

/* Com _WIN32_WINNT=0x0501 os headers podem nao declarar
 * CONDITION_VARIABLE (e so Vista+); a nossa versao tem a mesma forma -
 * um unico ponteiro - que e o que a libstdc++ espera encontrar. */
typedef struct xp_condition_variable
{
   PVOID Ptr;
} xp_condition_variable_t;

typedef struct xp_cv_state
{
   CRITICAL_SECTION lock;
   HANDLE semaphore;
   volatile LONG waiters;
} xp_cv_state_t;

static VOID WINAPI xp_impl_InitializeConditionVariable(xp_condition_variable_t *cond)
{
   xp_cv_state_t *state = (xp_cv_state_t*)calloc(1, sizeof(xp_cv_state_t));
   if (!state)
   {
      cond->Ptr = NULL;
      return;
   }
   InitializeCriticalSection(&state->lock);
   state->semaphore = CreateSemaphoreA(NULL, 0, 0x7fffffff, NULL);
   if (!state->semaphore)
   {
      DeleteCriticalSection(&state->lock);
      free(state);
      cond->Ptr = NULL;
      return;
   }
   cond->Ptr = state;
}

static BOOL WINAPI xp_impl_SleepConditionVariableCS(xp_condition_variable_t *cond,
      CRITICAL_SECTION *critical_section, DWORD timeout)
{
   xp_cv_state_t *state = (xp_cv_state_t*)cond->Ptr;
   DWORD result;

   if (!state)
      return FALSE;

   EnterCriticalSection(&state->lock);
   state->waiters++;
   LeaveCriticalSection(&state->lock);

   LeaveCriticalSection(critical_section);
   result = WaitForSingleObject(state->semaphore, timeout);
   EnterCriticalSection(critical_section);

   EnterCriticalSection(&state->lock);
   state->waiters--;
   LeaveCriticalSection(&state->lock);

   return result == WAIT_OBJECT_0;
}

/* Acorda um token se houver quem espere. Devolve TRUE mesmo sem
 * waiters: o comportamento de referencia e acordar ninguem e seguir. */
static BOOL xp_cv_wake(xp_condition_variable_t *cond, LONG count)
{
   xp_cv_state_t *state = (xp_cv_state_t*)cond->Ptr;
   LONG waiters;

   if (!state)
      return FALSE;

   EnterCriticalSection(&state->lock);
   waiters = state->waiters;
   LeaveCriticalSection(&state->lock);

   if (waiters <= 0)
      return TRUE;
   if (count > waiters)
      count = waiters;
   /* Libertar em blocos: se o semaforo estiver perto do maximo, um
    * ReleaseSemaphore gigante falha por inteiro e nao deposita token
    * nenhum; assim deposita-se o que couber. */
   while (count > 0)
   {
      LONG chunk = count > 1024 ? 1024 : count;
      if (!ReleaseSemaphore(state->semaphore, chunk, NULL))
         break;
      count -= chunk;
   }
   return TRUE;
}

static BOOL WINAPI xp_impl_WakeConditionVariable(xp_condition_variable_t *cond)
{
   return xp_cv_wake(cond, 1);
}

static BOOL WINAPI xp_impl_WakeAllConditionVariable(xp_condition_variable_t *cond)
{
   return xp_cv_wake(cond, 0x7fffffff);
}

/* GetThreadId so existe a partir do Vista. Para a thread actual,
 * GetCurrentThreadId (XP) devolve exactamente o mesmo valor. Para
 * outra thread, pergunta ao ntdll com NtQueryInformationThread, que
 * existe desde o NT4: a classe 0 (ThreadBasicInformation) traz o id
 * da thread no campo UniqueThreadId. Se nada disto estiver disponivel,
 * o valor do handle serve: handles vivos sao unicos dentro do processo. */
typedef LONG (NTAPI *xp_nt_query_information_thread_t)(
      HANDLE thread, ULONG information_class, PVOID information,
      ULONG information_length, PULONG return_length);

typedef struct xp_thread_basic_information
{
   LONG ExitStatus;
   PVOID TebBaseAddress;
   ULONG_PTR UniqueProcessId;
   ULONG_PTR UniqueThreadId;
   ULONG_PTR AffinityMask;
   LONG BasePriority;
   ULONG_PTR ServiceTableCookie;
} xp_thread_basic_information_t;

static DWORD WINAPI xp_impl_GetThreadId(HANDLE thread)
{
   xp_thread_basic_information_t info;
   xp_nt_query_information_thread_t query;
   HMODULE ntdll;

   if (thread == NULL)
      return 0;
   if (thread == GetCurrentThread())
      return GetCurrentThreadId();

   ntdll = GetModuleHandleA("ntdll.dll");
   if (ntdll)
   {
      query = (xp_nt_query_information_thread_t)GetProcAddress(
            ntdll, "NtQueryInformationThread");
      if (query && query(thread, 0, &info, sizeof(info), NULL) == 0
            && info.UniqueThreadId != 0)
         return (DWORD)info.UniqueThreadId;
   }

   return (DWORD)(ULONG_PTR)thread;
}

/* Nomes publicos que a libstdc++ referencia directamente. */
VOID WINAPI InitializeConditionVariable(xp_condition_variable_t *cond)
{
   xp_impl_InitializeConditionVariable(cond);
}

BOOL WINAPI SleepConditionVariableCS(xp_condition_variable_t *cond,
      CRITICAL_SECTION *critical_section, DWORD timeout)
{
   return xp_impl_SleepConditionVariableCS(cond, critical_section, timeout);
}

BOOL WINAPI WakeConditionVariable(xp_condition_variable_t *cond)
{
   return xp_impl_WakeConditionVariable(cond);
}

BOOL WINAPI WakeAllConditionVariable(xp_condition_variable_t *cond)
{
   return xp_impl_WakeAllConditionVariable(cond);
}

DWORD WINAPI GetThreadId(HANDLE thread)
{
   return xp_impl_GetThreadId(thread);
}

/* Os mesmos, para quem chama via dllimport (__imp_...). */
void *xp_imp_GetThreadId __asm__("__imp__GetThreadId@4")
   = (void *)xp_impl_GetThreadId;
void *xp_imp_InitializeConditionVariable __asm__("__imp__InitializeConditionVariable@4")
   = (void *)xp_impl_InitializeConditionVariable;
void *xp_imp_SleepConditionVariableCS __asm__("__imp__SleepConditionVariableCS@12")
   = (void *)xp_impl_SleepConditionVariableCS;
void *xp_imp_WakeConditionVariable __asm__("__imp__WakeConditionVariable@4")
   = (void *)xp_impl_WakeConditionVariable;
void *xp_imp_WakeAllConditionVariable __asm__("__imp__WakeAllConditionVariable@4")
   = (void *)xp_impl_WakeAllConditionVariable;

#endif /* _WIN32 */
