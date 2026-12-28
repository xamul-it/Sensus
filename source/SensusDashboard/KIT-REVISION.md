# Kit revision

This folder is the app-source snapshot from local SensusDashboard commit
`47f733b4869f46702acce9fcd4e8a2015307a296`. The `kit/` git submodule is not
embedded in this repository. To reconstruct the pinned build environment from
this folder, obtain the MIT sensus-kit at:

```sh
git clone https://github.com/AYastrebov/sensus-kit.git kit
git -C kit checkout 731d7882183613a4e47905af45b641b7551ff540
```

The local test helper assumes the sibling Radio Lab virtualenv; adapt the
Python path or install the simulator dependencies in your own environment.
