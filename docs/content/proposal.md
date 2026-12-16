---
title: Tape design proposal
layout: proposal
description: How Tape could store and query timestamped events on multiple timelines.
---

# Design proposal

## Motivation

Data visualization is a crucial part of development and debugging in robotics
and similar domains. It requires time-based logs that include 2D and 3D
visualizations, plots, events, text logs, and more. To store these logs, we
need a common, high-performance container format along with an SDK and
supporting tools.
