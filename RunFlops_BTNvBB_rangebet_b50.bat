@echo off
cd /d "%~dp0"
title Flop-list run: BTN vs BB SRP, range bet b50
PostflopSolver.exe --batch "BTNvBB_SRP_rangebet_b50.job.txt"
