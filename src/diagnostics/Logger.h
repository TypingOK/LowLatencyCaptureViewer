#pragma once

#include <windows.h>

#include <cstdio>
#include <string>

int TeeFwprintf(FILE* stream, const wchar_t* format, ...);
std::wstring HrText(HRESULT hr);
void LogHr(const wchar_t* where, HRESULT hr);
void OpenSavedLog(bool enabled);
void CloseSavedLog();
