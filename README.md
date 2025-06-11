# fakexanic

fakexanic is a Linux kernel module that emulates ExaNIC in software. fakexanic provides the same interface as regular exanic, and is also compatible with standard tools like `exanic-config` and others.

## Сurrent restrictions

This version supports emulation only in local loopback mode. Network packets sent to fakexanic will not go to the network. This will be fixed in future versions

## How to build a module

For development, you can deploy env (nix develop), which will have everything you need to run the build via make
```
nix develop
make
```

Or you can build a nix package like this:
```
nix build 
```
In this case, the compiled module will be located in `./result/lib/modules/<linux version>/extra/`
## How to test

The repository has a virtual machine configured in which you can test fakexanic. All the parameters of the virtual machine are in the file `./vm/cofiguration.nix`. To start the virtual machine, you need to run the command:
```
nix run .#testVm
```